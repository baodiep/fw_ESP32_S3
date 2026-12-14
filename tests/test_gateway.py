import json
import math
import os
import struct
import subprocess
import unittest
from unittest.mock import patch

import httpx
from fastapi.testclient import TestClient
from gateway import server


class VoiceTest(unittest.TestCase):
    def setUp(self):
        self.calls = []
        self.speech = server.wav(bytes(16000))
        params = {'DEVICE_TOKEN': 'x'*32, 'TTS_VOICE': 'demo'}
        for service in ('STT', 'CHAT', 'TTS'):
            params[service+'_BASE_URL'] = 'https://test.invalid/v1'
            params[service+'_MODEL'] = service
        env = patch.dict(os.environ, params, clear=True)
        env.start()
        self.addCleanup(env.stop)
        factory = patch.object(server, 'upstream', lambda: httpx.AsyncClient(
            transport=httpx.MockTransport(self.mock)))
        factory.start()
        self.addCleanup(factory.stop)
        self.client = TestClient(server.app)
        self.headers = {'authorization': 'Bearer '+'x'*32, 'content-type': 'application/octet-stream'}

    def mock(self, request):
        self.calls.append(request.url.path)
        if request.url.path.endswith('transcriptions'):
            self.assertIn(b'RIFF', request.content)
            return httpx.Response(200, json={'text': 'Xin chào'})
        if request.url.path.endswith('completions'):
            self.assertEqual(json.loads(request.content)['messages'][-1]['content'], 'Xin chào')
            return httpx.Response(200, json={'choices':[{'message':{'content':'Chào bạn.'}}]})
        self.assertEqual(json.loads(request.content)['input'], 'Chào bạn.')
        return httpx.Response(200, content=self.speech)

    def test_chain(self):
        r = self.client.post('/ask', headers=self.headers, content=bytes(32000))
        self.assertEqual(r.status_code, 200)
        self.assertEqual(self.calls, ['/v1/audio/transcriptions','/v1/chat/completions','/v1/audio/speech'])
        self.assertEqual(r.content,bytes(16000))
        self.assertEqual(r.headers['content-length'], '16000')

    def test_mp3_chain(self):
        # Encode a 0.5 s tone at 24 kHz; /ask must return raw 16 kHz mono PCM.
        tone = b''.join(struct.pack('<h', int(10000 * math.sin(2 * math.pi * 440 * i / 24000)))
                        for i in range(12000))
        for tag_version in ('0', '3'):
            with self.subTest(id3_version=tag_version):
                self.speech = subprocess.run(
                    ['ffmpeg', '-v', 'error', '-f', 's16le', '-ar', '24000', '-ac', '1',
                     '-i', 'pipe:0', '-c:a', 'libmp3lame', '-id3v2_version', tag_version,
                     '-write_xing', '0', '-f', 'mp3', 'pipe:1'],
                    input=tone, capture_output=True, check=True, timeout=5,
                ).stdout
                self.assertEqual(self.speech.startswith(b'ID3'), tag_version == '3')
                r = self.client.post('/ask', headers=self.headers, content=bytes(32000))
                self.assertEqual(r.status_code, 200)
                self.assertEqual(r.headers['content-type'], 'application/octet-stream')
                self.assertEqual(int(r.headers['content-length']), len(r.content))
                self.assertEqual(len(r.content) % 2, 0)
                # Streaming MP3 includes encoder padding.
                self.assertTrue(16000 <= len(r.content) <= 19200)
                self.assertGreater(max(sample for (sample,) in struct.iter_unpack('<h', r.content)), 4000)

    def test_unsupported_or_damaged_tts(self):
        for payload in (b'OggS' + bytes(48), b'ID3' + bytes(24)):
            with self.subTest(payload=payload[:4]):
                self.speech = payload
                r = self.client.post('/ask', headers=self.headers, content=bytes(32000))
                self.assertEqual(r.status_code, 502)
                self.assertEqual(r.json(), {'detail': 'Check gateway services'})

    def test_rejected(self):
        self.assertEqual(self.client.post('/ask').status_code,401)
        for size, code in [(4,422), (9001,422), (384002,413)]:
            r = self.client.post('/ask', headers=self.headers, content=bytes(size))
            self.assertEqual(r.status_code,code)
        self.assertFalse(self.calls)

    def test_timeout(self):
        with patch.object(server, 'pipeline', side_effect=TimeoutError):
            self.assertEqual(self.client.post('/ask', headers=self.headers, content=bytes(32000)).status_code,504)

    def test_missing_key(self):
        del os.environ['DEVICE_TOKEN']
        self.assertEqual(self.client.post('/ask', headers=self.headers, content=bytes(32000)).status_code,503)

    def test_optional_history(self):
        headers = dict(self.headers, **{'x-desk-history': '1'})
        r = self.client.post('/ask', headers=headers, content=bytes(32000))
        self.assertEqual(r.status_code, 200)
        self.assertEqual(r.headers['content-type'], 'application/vnd.desk.pcm')
        n = int.from_bytes(r.content[:2], 'big')
        record = json.loads(r.content[2:2+n])
        self.assertEqual(record['q'], 'Xin chào')
        self.assertEqual(record['a'], 'Chào bạn.')
        self.assertEqual(r.content[2+n:], bytes(16000))

    def test_excerpt_limit(self):
        for text in ('Đây là tiếng Việt', '🕒', '\\', '\n\t\r', '"'):
            record = server.excerpt(text*2000, text*3000)
            self.assertLessEqual(len(record), 770)
            self.assertEqual(len(record)-2, int.from_bytes(record[:2], 'big'))
            self.assertNotIn(b'\n', record)
            self.assertIn('utc', json.loads(record[2:]))
