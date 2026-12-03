import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {randomBytes} from 'node:crypto';
import {mkdtemp, rm} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {once} from 'node:events';
import {fileURLToPath} from 'node:url';

const data = await mkdtemp(join(tmpdir(), 'senyu-test-'));
const token = randomBytes(32).toString('hex');
let processHandle;
let base;

async function start() {
  const service = fileURLToPath(new URL('./senyu.mjs', import.meta.url));
  processHandle = spawn(process.execPath, [service], {
    env: {...process.env, SENYU_PORT: '0', SENYU_DATA_DIR: data, SENYU_TOKEN: token},
    stdio: ['ignore', 'pipe', 'inherit']
  });
  const output = await Promise.race([
    once(processHandle.stdout, 'data'),
    once(processHandle, 'exit').then(() => { throw new Error('Service exited before binding'); })
  ]);
  const match = /127\.0\.0\.1:(\d+)/.exec(output[0].toString());
  assert.ok(match);
  base = 'http://127.0.0.1:' + match[1];
}

async function stop() {
  if (!processHandle || processHandle.exitCode !== null) return;
  const stopped = once(processHandle, 'exit');
  processHandle.kill();
  await stopped;
}

function auth() {
  return {Authorization: 'Bearer ' + token};
}

function write(type, data) {
  return fetch(base + '/api/data', {method: 'POST', headers: {...auth(), 'Content-Type': 'application/json'},
    body: JSON.stringify({type, data})});
}

async function records() {
  const response = await fetch(base + '/api/data', {headers: auth()});
  assert.equal(response.status, 200);
  return (await response.json()).visits;
}

try {
  await start();
  assert.equal((await fetch(base + '/api/data')).status, 401);
  assert.deepEqual(await records(), []);
  const image = Buffer.from([0xff, 0xd8, 0xff, 0xd9]);
  const multipart = new FormData();
  multipart.append('file', new Blob([image], {type: 'image/jpeg'}), 'test.jpg');
  const uploaded = await fetch(base + '/api/photos', {method: 'POST', headers: auth(), body: multipart});
  assert.equal(uploaded.status, 200);
  const {url} = await uploaded.json();
  assert.match(url, /^\/api\/photos\/[a-f0-9]{64}\.jpg$/);
  const photoResponse = await fetch(base + url);
  assert.equal(photoResponse.headers.get('Content-Type'), 'image/jpeg');
  assert.deepEqual(Buffer.from(await photoResponse.arrayBuffer()), image);
  const visit = {id: 'synthetic-visit', owner: '测试畜主', phone: '123456', address: '测试地址', animal: '牛',
    date: '2026-11-23', symptoms: '测试症状', diagnosis: '测试诊断', fee: 72.50, photos: [url],
    drugs: [{id: 'm1', name: '阿莫西林', unit: 'g', quantity: 2.25}], followDate: '2026-11-24'};
  assert.equal((await write('visit', {...visit, id: 'invalid', date: '2026-02-31'})).status, 400);
  const results = await Promise.all([write('visit', visit), write('visit', visit), write('visit', {...visit, id: 'other'})]);
  for (const result of results) assert.equal(result.status, 200);
  assert.equal((await records()).length, 2);
  assert.equal((await write('follow', {id: visit.id, followNote: '测试回访结果'})).status, 200);
  await stop();
  await start();
  const saved = (await records()).find(record => record.id === visit.id);
  assert.equal(saved.followDone, true);
  assert.equal(saved.followNote, '测试回访结果');
  assert.equal(saved.fee, 72.50);
  assert.deepEqual(saved.photos, [url]);
  console.log('PASS: auth, JPEG upload/download, validation, concurrent idempotent saves, follow-up, restart persistence.');
} finally {
  await stop();
  await rm(data, {recursive: true, force: true});
}
