"""One-device Vietnamese push-to-talk gateway. No provider defaults."""
import asyncio
import hmac
import io
import json
import time
import os
import wave

import httpx
from fastapi import FastAPI, HTTPException, Request, Response

app = FastAPI(docs_url=None, redoc_url=None, openapi_url=None)
rate = 16_000
limit = 12 * rate * 2
lock = asyncio.Lock()


def wav(pcm):
    buf = io.BytesIO()
    with wave.open(buf, 'wb') as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(rate)
        f.writeframes(pcm)
    return buf.getvalue()


def audio_format(audio):
    if audio[:4] == b'RIFF' and audio[8:12] == b'WAVE':
        return 'wav'
    if len(audio) >= 10 and audio[:3] == b'ID3':
        return 'mp3'
    # MP3 streams can start with an MPEG Layer III frame instead of an ID3 tag.
    if len(audio) >= 4 and audio[0] == 0xff and (audio[1] & 0xe6) == 0xe2:
        version = (audio[1] >> 3) & 3
        bit_rate = audio[2] >> 4
        sample_rate = (audio[2] >> 2) & 3
        if version != 1 and 0 < bit_rate < 15 and sample_rate != 3:
            return 'mp3'
    raise ValueError("Unsupported audio format")


async def convert(audio):
    # Allow only explicit WAV/MP3 demuxers over stdin, never provider URLs.
    fmt = audio_format(audio)
    proc = await asyncio.create_subprocess_exec(
        'ffmpeg', '-v', 'error', '-protocol_whitelist', 'pipe', '-f', fmt,
        '-i', 'pipe:0', '-t', '45', '-ac', '1', '-ar', str(rate), '-f', 's16le', 'pipe:1',
        stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.DEVNULL)
    try:
        result, _ = await asyncio.wait_for(proc.communicate(audio), timeout=5)
    finally:
        if proc.returncode is None:
            proc.kill()
            await proc.wait()
    if proc.returncode or not result or len(result) > rate * 2 * 45:
        raise ValueError("Invalid audio")
    return result


def upstream():
    return httpx.AsyncClient(timeout=20, trust_env=False, follow_redirects=False)


async def pipeline(pcm):
    async with upstream() as client:
        async def send(stage, route, **kwargs):
            base = os.environ[stage+'_BASE_URL'].rstrip('/')
            url = httpx.URL(base+'/'+route)
            if url.scheme not in ('https', 'http') or url.userinfo:
                raise ValueError("Invalid endpoint")
            key = os.environ.get(stage+'_KEY', '')
            headers = {'Authorization': 'Bearer '+key} if key else {}
            async with client.stream('POST', url, headers=headers, **kwargs) as reply:
                reply.raise_for_status()
                data = bytearray()
                async for part in reply.aiter_bytes():
                    if len(data)+len(part) > (10_000_000 if stage == "TTS" else 128_000):
                        raise ValueError("Oversized response")
                    data.extend(part)
                return httpx.Response(200, content=bytes(data))

        result = await send("STT", "audio/transcriptions",
                            files={'file': ('question.wav', wav(pcm), 'audio/wav')},
                            data={'model': os.environ['STT_MODEL'], 'language': 'vi'})
        question = result.json()['text'].strip()
        if not question:
            raise HTTPException(422, "Empty transcription")
        chat = await send("CHAT", "chat/completions", json={
            'model': os.environ['CHAT_MODEL'], 'max_tokens': 180, 'stream': False,
            'messages': [
                {'role': 'system', 'content': 'Trả lời bằng tiếng Việt, tối đa 3 câu ngắn để đọc qua loa. Không dùng Markdown.'},
                {'role': 'user', 'content': question[:2000]}]})
        answer = chat.json()['choices'][0]['message']['content'].strip()
        if not answer:
            raise ValueError("Empty answer")
        speech = await send("TTS", "audio/speech", json={
            'model': os.environ['TTS_MODEL'], 'voice': os.environ['TTS_VOICE'],
            'input': answer[:700], 'response_format': 'wav'})
        return await convert(speech.content), question, answer


def excerpt(question, answer):
    # Bound the size by encoded bytes, including JSON escapes.
    def clipped(value, budget):
        value = ' '.join(value.split())
        while len(json.dumps(value, ensure_ascii=False).encode()) > budget:
            value = value[:max(0, len(value) * 9 // 10)]
        return value

    text = json.dumps({'utc': int(time.time()), 'q': clipped(question[:2000], 232),
                       'a': clipped(answer[:700], 472)}, ensure_ascii=False).encode()
    return len(text).to_bytes(2, 'big') + text


@app.post('/ask')
async def ask(request: Request):
    token = os.environ.get('DEVICE_TOKEN', '')
    if not token.isascii() or not 24 <= len(token) <= 128:
        raise HTTPException(503, "Device token missing")
    if not hmac.compare_digest(request.headers.get('authorization', '').encode(),
                               ('Bearer '+token).encode()):
        raise HTTPException(401)
    if request.headers.get('content-type') != 'application/octet-stream':
        raise HTTPException(415)
    if lock.locked():
        raise HTTPException(429)
    async with lock:
        try:
            async with asyncio.timeout(40):
                data = bytearray()
                async for part in request.stream():
                    if len(data)+len(part)>limit:
                        raise HTTPException(413)
                    data.extend(part)
                if len(data) < 8000 or len(data)%2:
                    raise HTTPException(422)
                result, question, answer = await pipeline(bytes(data))
        except HTTPException:
            raise
        except TimeoutError:
            raise HTTPException(504, "Timeout") from None
        except Exception:
            # Never include the transcript, URL or provider response in errors.
            raise HTTPException(502, "Check gateway services") from None
    media = 'application/octet-stream'
    if request.headers.get('x-desk-history') == '1':
        result = excerpt(question, answer) + result
        media = 'application/vnd.desk.pcm'
    return Response(result, media_type=media,
                    headers={'Cache-Control': 'no-store'})
