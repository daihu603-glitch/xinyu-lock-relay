import {createServer} from 'node:http';
import {createHash, createHmac, randomUUID, timingSafeEqual} from 'node:crypto';
import {createReadStream} from 'node:fs';
import {mkdir, open, readFile, rename, stat, unlink} from 'node:fs/promises';
import {resolve, join} from 'node:path';
import {pipeline} from 'node:stream/promises';

const token = process.env.SENYU_TOKEN;
const dataDir = resolve(process.env.SENYU_DATA_DIR || './senyu-data');
const photoDir = join(dataDir, 'photos');
const dataFile = join(dataDir, 'visits.json');
const port = Number(process.env.SENYU_PORT || 8787);
if (!token || !/^[!-~]{32,256}$/.test(token)) throw new Error('Set SENYU_TOKEN to a random token of at least 32 characters.');
await mkdir(photoDir, {recursive: true, mode: 0o700});
let visits;
try { visits = JSON.parse(await readFile(dataFile, 'utf8')); }
catch (error) {
  if (error.code !== 'ENOENT') throw error;
  visits = [];
}
if (!Array.isArray(visits)) throw new Error('Invalid visits file.');
const secret = secretDigest('Bearer ' + token);
let writes = Promise.resolve();

class HttpError extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

function secretDigest(value) {
  return createHash('sha256').update(value).digest();
}

function reply(response, status, body) {
  response.writeHead(status, {'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store'});
  response.end(JSON.stringify(body));
}

async function collect(request, max) {
  const chunks = [];
  let length = 0;
  for await (const chunk of request) {
    length += chunk.length;
    if (length > max) throw new HttpError(413, '请求体过大');
    chunks.push(chunk);
  }
  return Buffer.concat(chunks, length);
}

async function writeAtomic(path, content) {
  const temp = path + '.' + randomUUID() + '.tmp';
  try {
    const file = await open(temp, 'wx', 0o600);
    try {
      await file.writeFile(content);
      await file.sync();
    } finally { await file.close(); }
    await rename(temp, path);
  } catch (error) {
    await unlink(temp).catch(() => {});
    throw error;
  }
}

function required(value, maximum) {
  if (typeof value !== 'string' || !value.trim() || value.length > maximum) throw new HttpError(400, '必填字段有误');
  return value.trim();
}

function visitDate(value) {
  if (typeof value !== 'string' || !/^\d{4}-\d{2}-\d{2}$/.test(value)) throw new HttpError(400, '日期格式有误');
  const parsed = new Date(value + 'T00:00:00Z');
  if (Number.isNaN(parsed.valueOf()) || parsed.toISOString().slice(0, 10) !== value) throw new HttpError(400, '日期有误');
  return value;
}

function visitRecord(data) {
  if (!Array.isArray(data.drugs) || data.drugs.length > 100 || !Array.isArray(data.photos) || data.photos.length > 6 ||
      typeof data.fee !== 'number' || !Number.isFinite(data.fee) || data.fee < 0) throw new HttpError(400, '出诊数据格式有误');
  return {
    id: required(data.id, 100), owner: required(data.owner, 200), phone: required(data.phone, 100),
    address: required(data.address, 1000), animal: required(data.animal, 100), date: visitDate(data.date),
    symptoms: required(data.symptoms, 20000), diagnosis: required(data.diagnosis, 20000), fee: data.fee,
    followDate: data.followDate ? visitDate(data.followDate) : '', followDone: data.followDone === true,
    followNote: data.followDone === true ? required(data.followNote, 20000) : '',
    drugs: data.drugs.map(drug => {
      if (!drug || !Number.isFinite(drug.quantity) || drug.quantity <= 0) throw new HttpError(400, '用量有误');
      return {id: required(drug.id, 100), name: required(drug.name, 200), unit: required(drug.unit, 40), quantity: drug.quantity};
    }),
    photos: data.photos.map(url => {
      if (typeof url !== 'string' || !/^\/api\/photos\/[a-f0-9]{64}\.jpg$/.test(url)) {
        throw new HttpError(400, '照片地址需要来自本服务');
      }
      return url;
    })
  };
}

function mutate(type, data) {
  const operation = writes.then(async () => {
    const id = required(data.id, 100);
    const prior = visits.find(visit => visit.id === id);
    let next;
    if (type === 'visit') {
      if (prior) return;
      next = [visitRecord(data), ...visits];
    } else {
      if (!prior || !prior.followDate) throw new HttpError(404, '未找到对应的回访');
      const note = required(data.followNote, 20000);
      next = visits.map(visit => visit === prior ? {...visit, followDone: true, followNote: note} : visit);
    }
    await writeAtomic(dataFile, JSON.stringify(next));
    visits = next;
  });
  writes = operation.catch(() => {});
  return operation;
}

async function upload(request) {
  const contentType = request.headers['content-type'] || '';
  if (!contentType.startsWith('multipart/form-data;')) throw new HttpError(400, '请上传照片文件');
  const body = await collect(request, 10 * 1024 * 1024);
  let form;
  try { form = await new Response(body, {headers: {'Content-Type': contentType}}).formData(); }
  catch { throw new HttpError(400, '无法读取照片表单'); }
  const file = form.get('file');
  if (!file || typeof file.arrayBuffer !== 'function') throw new HttpError(400, '缺少照片文件');
  const bytes = Buffer.from(await file.arrayBuffer());
  if (bytes.length < 4 || bytes[0] !== 0xff || bytes[1] !== 0xd8 || bytes[2] !== 0xff) {
    throw new HttpError(400, '请上传 JPEG 照片');
  }
  const key = createHmac('sha256', token).update(bytes).digest('hex') + '.jpg';
  await writeAtomic(join(photoDir, key), bytes);
  return '/api/photos/' + key;
}

const server = createServer(async (request, response) => {
  try {
    const path = new URL(request.url, 'http://localhost').pathname;
    const photoMatch = /^\/api\/photos\/([a-f0-9]{64}\.jpg)$/.exec(path);
    if (request.method === 'GET' && photoMatch) {
      const file = join(photoDir, photoMatch[1]);
      const info = await stat(file).catch(error => {
        if (error.code === 'ENOENT') throw new HttpError(404, '照片不存在');
        throw error;
      });
      response.writeHead(200, {'Content-Type': 'image/jpeg', 'Content-Length': info.size,
        'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'private, no-store'});
      await pipeline(createReadStream(file), response);
      return;
    }
    if (!timingSafeEqual(secretDigest(request.headers.authorization || ''), secret)) throw new HttpError(401, '需要有效的访问令牌');
    if (path === '/api/data' && request.method === 'GET') {
      reply(response, 200, {visits});
    } else if (path === '/api/data' && request.method === 'POST') {
      let payload;
      const body = await collect(request, 1024 * 1024);
      try { payload = JSON.parse(body); }
      catch { throw new HttpError(400, '无法读取 JSON'); }
      const {type, data} = payload || {};
      if (!['visit', 'follow'].includes(type) || !data || typeof data !== 'object') throw new HttpError(400, '未知业务操作');
      await mutate(type, data);
      reply(response, 200, {ok: true});
    } else if (path === '/api/photos' && request.method === 'POST') {
      reply(response, 200, {url: await upload(request)});
    } else {
      throw new HttpError(404, '接口不存在');
    }
  } catch (error) {
    if (response.headersSent || response.destroyed) return;
    if (!error.status) console.error('Senyu request failed:', error.code || error.name);
    reply(response, error.status || 500, {error: error.status ? error.message : '服务暂时无法保存数据'});
  }
});
server.listen(port, '127.0.0.1', () => console.log('Senyu sync service listening on 127.0.0.1:' + server.address().port));
