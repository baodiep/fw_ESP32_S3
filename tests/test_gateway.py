import json
import os
import unittest
from unittest.mock import patch

import httpx
from fastapi.testclient import TestClient
from gateway import server


class VoiceTest(unittest.TestCase):
    def setUp(self):
        self.calls = []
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
        return httpx.Response(200, content=server.wav(bytes(16000)))

    def test_chain(self):
        r = self.client.post('/ask', headers=self.headers, content=bytes(32000))
        self.assertEqual(r.status_code, 200)
        self.assertEqual(self.calls, ['/v1/audio/transcriptions','/v1/chat/completions','/v1/audio/speech'])
        self.assertEqual(r.content,bytes(16000))
        self.assertEqual(r.headers['content-length'], '16000')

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
