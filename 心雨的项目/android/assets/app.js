'use strict';

const animals = ['牛', '羊', '猪', '鸡', '鸭', '犬', '猫', '其他'];
const medicines = [
  ['m1', '阿莫西林', 'g'], ['m2', '氟苯尼考', 'mL'], ['m3', '伊维菌素', 'mL'],
  ['m4', '维生素 C', 'mL'], ['m5', '葡萄糖注射液', 'mL'], ['m6', '电解多维', 'g']
].map(([id, name, unit]) => ({id, name, unit}));
const tabs = [
  ['home', '⌂', '首页'], ['visit', '⊕', '新建'], ['records', '▤', '记录'],
  ['followups', '◷', '回访'], ['clients', '♧', '档案']
];
const screen = document.querySelector('#screen');
const nav = document.querySelector('#nav');
const dialog = document.querySelector('#dialog');
const notice = document.querySelector('#message');
const syncStatus = document.querySelector('#sync-status');
const native = window.Senyu;
const text = value => String(value ?? '');
const escapes = {'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'};
const h = value => text(value).replace(/[&<>"']/g, char => escapes[char]);
const date = (value = new Date()) =>
  [value.getFullYear(), String(value.getMonth() + 1).padStart(2, '0'), String(value.getDate()).padStart(2, '0')].join('-');
const money = value => '¥ ' + (Number(value) || 0).toLocaleString('zh-CN', {minimumFractionDigits: 2, maximumFractionDigits: 2});
const number = value => (Number(value) || 0).toLocaleString('zh-CN', {maximumFractionDigits: 8});
const empty = content => '<p class="empty">' + h(content) + '</p>';
const draftDefaults = () => ({
  owner: '', phone: '', address: '', animal: '牛', date: date(), symptoms: '', diagnosis: '',
  drugs: [], fee: '', followDate: '', photos: [], audio: ''
});
let readError = false;
let state;
try {
  const raw = JSON.parse(native.load());
  state = Object.assign({visits: [], draft: null, address: '', token: '', pending: [], lastSync: ''}, raw);
  if (!Array.isArray(state.visits) || !Array.isArray(state.pending)) throw new Error();
} catch {
  readError = true;
  state = {visits: [], draft: null, address: '', token: '', pending: [], lastSync: ''};
}
const filters = {records: '', clients: ''};
const requests = new Map();
let page = 'home';
let returnPage = 'home';
let period = '本周';
let noticeTimer;
let recording = false;
let mediaPending = false;
let syncing = false;
let syncFailure = '';
let syncTimer;
let draftTimer;

function notify(message) {
  clearTimeout(noticeTimer);
  notice.textContent = message;
  noticeTimer = setTimeout(() => { notice.textContent = ''; }, 4400);
}

function commit(next = state) {
  clearTimeout(draftTimer);
  if (readError || !native.store(JSON.stringify(next))) {
    notify('本机数据写入失败，请检查存储空间');
    return false;
  }
  state = next;
  return true;
}

function updateDraft() {
  clearTimeout(draftTimer);
  draftTimer = setTimeout(() => commit(), 350);
}

function button(label, action, id, style = 'soft') {
  return '<button type="button" class="' + style + '" data-action="' + action + '"' +
    (id == null ? '' : ' data-id="' + h(id) + '"') + '>' + h(label) + '</button>';
}

function heading(title, note = '') {
  return '<header class="pagehead"><h1>' + h(title) + '</h1>' +
    (note ? '<p class="meta">' + h(note) + '</p>' : '') + '</header>';
}

function panel(title, body, action = '') {
  return '<section class="panel"><div class="row"><h2>' + h(title) + '</h2>' + action +
    '</div><div class="list">' + body + '</div></section>';
}

function metric(title, value) {
  return '<div class="metric"><span class="meta">' + h(title) + '</span><strong>' + h(value) + '</strong></div>';
}

function activeVisits() {
  return [...state.visits].sort((a, b) => b.date.localeCompare(a.date));
}

function monthly() {
  return activeVisits().filter(visit => visit.date.slice(0, 7) === date().slice(0, 7));
}

function income(visits) {
  return money(visits.reduce((total, visit) => total + Math.round((Number(visit.fee) || 0) * 100), 0) / 100);
}

function visitRow(visit, contacts = false) {
  return '<button type="button" class="item entry" data-action="detail" data-id="' + h(visit.id) + '">' +
    '<div class="row"><strong>' + h(visit.owner + ' · ' + visit.animal) + '</strong><span class="amount">' + h(money(visit.fee)) +
    '</span></div><div class="meta">' + h(visit.date + ' · ' + visit.diagnosis) + '</div>' +
    (contacts ? '<div class="meta">' + h(visit.phone + ' · ' + visit.address) + '</div>' : '') + '</button>';
}

function followRow(visit, full) {
  const due = !visit.followDone && visit.followDate <= date();
  const label = visit.followDone ? '已完成' : due ? '待回访' : '已预约';
  return '<article class="item"><div class="row"><strong>' + h(visit.owner + ' · ' + visit.animal) +
    '</strong><span class="badge ' + (due ? 'due' : '') + '">' + label + '</span></div><div class="meta">' +
    h(visit.followDate + ' · ' + visit.diagnosis) + '</div>' +
    (full ? visit.followDone ? '<div class="meta">结果：' + h(visit.followNote) + '</div>' :
      '<div class="actions">' + button('记录回访结果', 'follow', visit.id) + '</div>' : '') + '</article>';
}

function home() {
  const visits = activeVisits();
  const month = monthly();
  const due = visits.filter(visit => visit.followDate && !visit.followDone && visit.followDate <= date())
    .sort((a, b) => a.followDate.localeCompare(b.followDate));
  return '<section class="hero"><p>' + date() + '</p><h1>出诊工作台</h1>' +
    button('＋ 新建出诊记录', 'go', 'visit', 'primary') + '</section>' +
    '<div class="grid">' + metric('本月出诊', month.length + ' 次') + metric('本月收入', income(month)) +
    metric('待回访', due.length + ' 项') + metric('累计记录', visits.length + ' 条') + '</div>' +
    '<div class="chips space">' + button('用药汇总', 'go', 'medicines') + button('统计', 'go', 'stats') + '</div>' +
    panel('待办回访', due.map(visit => followRow(visit, false)).join('') || empty('暂无到期回访'), button('全部', 'go', 'followups')) +
    panel('最近出诊', visits.slice(0, 5).map(visit => visitRow(visit)).join('') || empty('暂无出诊记录'), button('查看全部', 'go', 'records'));
}

function field(key, label, type = 'text', placeholder = '') {
  const value = state.draft[key];
  const common = ' name="' + key + '" data-field="' + key + '" placeholder="' + h(placeholder) + '"';
  const input = type === 'area' ? '<textarea' + common + '>' + h(value) + '</textarea>' :
    '<input type="' + type + '"' + common + ' value="' + h(value) + '"' +
      (type === 'number' ? ' min="0" step="0.01" inputmode="decimal"' : '') + '>';
  return '<label class="field"><span>' + h(label) + '</span>' + input + '</label>';
}

function photoSource(value) {
  if (/^[a-f0-9-]{36}\.jpg$/.test(value)) return '/media/' + value;
  try {
    const url = text(value).startsWith('/') ? new URL(value, state.address) : new URL(value);
    return url.protocol === 'https:' && !url.username && !url.password ? url.href : '';
  } catch { return ''; }
}

function photos(items, removable) {
  const images = items.map((item, index) => {
    const src = photoSource(item);
    if (!src) return '';
    return '<div class="photo"><button type="button" data-action="preview" data-id="' + h(src) + '" aria-label="查看照片 ' + (index + 1) +
      '"><img src="' + h(src) + '" alt="现场照片 ' + (index + 1) + '" loading="lazy"></button>' +
      (removable ? '<button type="button" class="remove" data-action="remove-photo" data-id="' + index +
        '" aria-label="移除照片 ' + (index + 1) + '">×</button>' : '') + '</div>';
  }).join('');
  return images ? '<div class="photos">' + images + '</div>' : '';
}

function visitForm() {
  const draft = state.draft;
  const options = animals.map(animal => '<option' + (animal === draft.animal ? ' selected' : '') + '>' + animal + '</option>');
  return heading('新建出诊记录', '本机保存' + (state.address ? ' · 联网后同步' : '')) +
    '<form class="panel" id="visit-form" novalidate>' +
    field('owner', '畜主姓名 *', 'text', '请输入姓名') + field('phone', '联系电话 *', 'tel', '请输入电话') +
    field('address', '出诊地址 *', 'text', '请输入地址') +
    '<div class="pair"><label class="field"><span>畜种 *</span><select name="animal" data-field="animal">' +
    options.join('') + '</select></label>' + field('date', '出诊日期 *', 'date') + '</div>' +
    field('symptoms', '症状描述 *', 'area', '描述症状、发病时间等') +
    '<div id="voice-actions">' + voiceActions() + '</div>' +
    field('diagnosis', '诊断 *', 'area', '填写诊断结果') +
    '<h3 class="space">常用药物</h3><div id="drug-choices">' + drugChoices() + '</div>' +
    '<div class="pair space">' + field('fee', '收费金额（元） *', 'number', '0.00') +
    field('followDate', '预约回访日期', 'date') + '</div>' +
    '<h3>现场照片</h3><div id="photo-actions">' + photoActions() + '</div>' +
    '<div class="actions"><button type="submit" class="primary full"' + (recording || mediaPending ? ' disabled' : '') +
    '>' + (state.address ? '保存并同步' : '保存出诊记录') + '</button></div></form>';
}

function voiceActions() {
  return '<div class="chips">' + button(recording ? '停止录音' : '录制语音', recording ? 'stop' : 'record') +
    (state.draft.audio && !recording ? button('播放录音', 'play', state.draft.audio) + button('移除录音', 'remove-audio') : '') +
    '</div><p class="meta space">语音转文字可使用手机输入法的麦克风。</p>';
}

function photoActions() {
  const {photos: items} = state.draft;
  const canAdd = items.length < 6 && !mediaPending;
  return '<p class="meta">' + (mediaPending ? '正在处理照片…' : items.length + ' / 6 张') + '</p>' +
    (canAdd ? '<div class="chips space">' + button('拍照', 'camera') + button('从相册选择', 'gallery') + '</div>' : '') +
    photos(items, true);
}

function chip(name, action, id, selected) {
  return '<button type="button" class="chip" data-action="' + action + '" data-id="' + h(id) + '" aria-pressed="' +
    selected + '">' + h(name) + '</button>';
}

function drugChoices() {
  const drugs = state.draft.drugs;
  return '<div class="chips">' + medicines.map(med => chip(med.name, 'drug', med.id, drugs.some(drug => drug.id === med.id))).join('') +
    '</div>' + drugs.map(drug => '<label class="row dose"><span>' + h(drug.name) +
      '</span><input type="number" min="0" step="any" inputmode="decimal" aria-label="' + h(drug.name + '用量') +
      '" data-dose="' + h(drug.id) + '" value="' + h(drug.quantity) + '"><span>' + h(drug.unit) + '</span></label>').join('');
}

function searchPage() {
  const records = page === 'records';
  const placeholder = records ? '搜索畜主、电话、地址或诊断' : '搜索畜主、电话或地址';
  return heading(records ? '出诊记录' : '客户档案') + '<input class="search" type="search" id="search" aria-label="' +
    placeholder + '" placeholder="' + placeholder + '" value="' + h(filters[page]) +
    '"><section class="panel" id="results">' + searchResults() + '</section>';
}

const phoneKey = value => text(value).replace(/[\s()（）-]/g, '');
function clients() {
  const byPhone = new Map();
  for (const visit of activeVisits()) {
    const key = phoneKey(visit.phone) || 'visit:' + visit.id;
    if (!byPhone.has(key)) byPhone.set(key, {key, ...visit, visits: []});
    byPhone.get(key).visits.push(visit);
  }
  return [...byPhone.values()];
}

function searchResults() {
  const isRecords = page === 'records';
  const items = isRecords ? activeVisits() : clients();
  const query = filters[page].trim().toLowerCase();
  const match = item => [item.owner, item.phone, item.address, isRecords ? item.diagnosis : ''].some(
    value => text(value).toLowerCase().includes(query)) || (phoneKey(query) && phoneKey(item.phone).includes(phoneKey(query)));
  return items.filter(match).map(item => isRecords ? visitRow(item, true) :
    '<button class="item entry" type="button" data-action="client" data-id="' + h(item.key) + '"><div class="row"><strong>' +
    h(item.owner) + '</strong><span class="badge">' + item.visits.length + ' 次出诊</span></div><p class="meta">' +
    h(item.phone + ' · ' + item.address) + '</p></button>').join('') ||
    empty(query ? '没有符合条件的结果' : isRecords ? '暂无出诊记录' : '新建出诊后会自动建立档案');
}

function followups() {
  const visits = activeVisits().filter(visit => visit.followDate).sort((a, b) =>
    Number(a.followDone) - Number(b.followDone) || a.followDate.localeCompare(b.followDate));
  return heading('回访') + '<section class="panel">' +
    (visits.map(visit => followRow(visit, true)).join('') || empty('尚未设置回访')) + '</section>';
}

function medicineSummary() {
  const today = date();
  const monday = new Date();
  monday.setDate(monday.getDate() - (monday.getDay() + 6) % 7);
  const start = period === '本周' ? date(monday) : period === '本月' ? today.slice(0, 7) + '-01' : today;
  const totals = new Map();
  for (const visit of activeVisits().filter(item => item.date >= start && item.date <= today)) {
    for (const drug of visit.drugs) {
      const key = JSON.stringify([drug.name, drug.unit]);
      if (!totals.has(key)) totals.set(key, {name: drug.name, unit: drug.unit, quantity: 0, ids: new Set()});
      const item = totals.get(key);
      item.quantity += Number(drug.quantity) || 0;
      item.ids.add(visit.id);
    }
  }
  const rows = [...totals.values()].sort((a, b) => b.ids.size - a.ids.size).map(item =>
    '<div class="item"><div class="row"><strong>' + h(item.name) + '</strong><span class="amount">' +
    h(number(item.quantity) + ' ' + item.unit) + '</span></div><p class="meta">' + item.ids.size + ' 次出诊使用</p></div>');
  return heading('用药汇总', start + ' 至 ' + today) + '<div class="chips space">' +
    ['今天', '本周', '本月'].map(value => chip(value, 'period', value, value === period)).join('') +
    '</div>' + panel('药物用量', rows.join('') || empty('这段时间暂无用药记录'));
}

function stats() {
  const month = monthly();
  const rows = values => {
    const counts = new Map();
    for (const name of values) counts.set(name, (counts.get(name) || 0) + 1);
    return [...counts.entries()].sort((a, b) => b[1] - a[1]).map(([name, count]) =>
      '<div class="item row"><strong>' + h(name) + '</strong><span>' + count + ' 次</span></div>').join('') ||
      empty('本月暂无记录');
  };
  return heading('本月统计', date().slice(0, 7)) + '<div class="grid">' +
    metric('本月出诊', month.length + ' 次') + metric('本月收入', income(month)) + '</div>' +
    panel('畜种分布', rows(month.map(visit => visit.animal))) +
    panel('常用药物', rows(month.flatMap(visit => [...new Set(visit.drugs.map(drug => drug.name))])));
}

function render() {
  const views = {home, visit: visitForm, records: searchPage, clients: searchPage, followups, medicines: medicineSummary, stats};
  screen.innerHTML = readError ? heading('无法读取本机数据', '请保留应用，避免卸载后丢失数据。') : views[page]();
  nav.innerHTML = tabs.map(([key, symbol, label]) =>
    '<button type="button" data-action="go" data-id="' + key + '"' +
    (page === key ? ' aria-current="page"' : '') + '><span class="nav-symbol" aria-hidden="true">' +
    symbol + '</span>' + label + '</button>').join('');
  renderSyncStatus();
}

function go(target) {
  if (readError || page === target) return;
  if (mediaPending || recording) {
    notify('请先完成照片处理或结束录音');
    return;
  }
  if (page === 'visit' && !commit()) return;
  if (target === 'visit') state.draft ||= draftDefaults();
  if (target === 'medicines' || target === 'stats') returnPage = page;
  page = target;
  closeDialog();
  render();
  window.scrollTo(0, 0);
  scheduleSync();
}

function showDialog(title, content) {
  dialog.innerHTML = '<h2>' + h(title) + '</h2>' + content;
  if (!dialog.open) dialog.showModal();
  dialog.scrollTop = 0;
}

function closeDialog() {
  if (dialog.open) dialog.close();
}

const closeButton = () => '<div class="actions">' + button('关闭', 'close') + '</div>';

function findVisit(id) {
  return state.visits.find(visit => visit.id === id);
}

function detail(id) {
  const visit = findVisit(id);
  if (!visit) return;
  const drugs = visit.drugs.map(drug => drug.name + ' ' + number(drug.quantity) + ' ' + drug.unit).join('；');
  const rows = [
    ['日期', visit.date], ['电话', visit.phone], ['地址', visit.address], ['症状', visit.symptoms],
    ['诊断', visit.diagnosis], ['用药', drugs || '无'], ['收费', money(visit.fee)]
  ];
  if (visit.followDate) rows.push(['回访', visit.followDate + (visit.followDone ? ' · 已完成' : '')]);
  if (visit.followNote) rows.push(['回访结果', visit.followNote]);
  showDialog(visit.owner + ' · ' + visit.animal,
    '<dl class="detail">' + rows.map(([label, value]) => '<dt>' + h(label) + '</dt><dd>' + h(value) + '</dd>').join('') +
    '</dl>' + photos(visit.photos, false) +
    (visit.audio ? '<div class="actions">' + button('播放现场录音', 'play', visit.audio) + '</div>' : '') + closeButton());
}

function clientDetail(key) {
  const client = clients().find(item => item.key === key);
  if (!client) return;
  showDialog(client.owner + ' 的诊疗历史', '<p class="meta">' + h(client.phone + ' · ' + client.address) +
    '</p><div class="list">' + client.visits.map(visit => visitRow(visit)).join('') + '</div>' + closeButton());
}

function followDialog(id) {
  showDialog('完成回访', '<form id="follow-form" data-id="' + h(id) +
    '"><label class="field"><span>回访结果</span><textarea name="note" required placeholder="填写恢复情况与后续安排"></textarea></label>' +
    '<div class="actions"><button type="submit" class="primary">保存回访结果</button>' + button('取消', 'close') + '</div></form>');
}

function pendingWith(type, id) {
  return [...state.pending.filter(item => item.type !== type || item.id !== id), {type, id}];
}

function saveVisit() {
  if (recording || mediaPending) return;
  const visit = JSON.parse(JSON.stringify(state.draft));
  for (const key of ['owner', 'phone', 'address', 'animal', 'date', 'symptoms', 'diagnosis', 'fee']) {
    visit[key] = text(visit[key]).trim();
    if (!visit[key]) {
      screen.querySelector('[name="' + key + '"]').focus();
      notify('请填写所有必填项');
      return;
    }
  }
  const fee = Number(visit.fee);
  if (!Number.isFinite(fee) || fee < 0 || fee > 99999999 || Math.abs(fee * 100 - Math.round(fee * 100)) > 0.00001) {
    notify('请输入有效的收费金额，最多两位小数');
    return;
  }
  if (visit.drugs.some(drug => text(drug.quantity).trim() === '' || !Number.isFinite(Number(drug.quantity)) || Number(drug.quantity) <= 0)) {
    notify('请为选中的药物填写大于 0 的用量');
    return;
  }
  visit.id = crypto.randomUUID();
  visit.fee = fee;
  visit.drugs = visit.drugs.map(drug => ({...drug, quantity: Number(drug.quantity)}));
  visit.followDone = false;
  visit.followNote = '';
  if (!commit({...state, draft: null, visits: [visit, ...state.visits], pending: pendingWith('visit', visit.id)})) return;
  page = 'records';
  filters.records = '';
  render();
  window.scrollTo(0, 0);
  notify('已保存到本机');
  if (state.address) scheduleSync(0);
}

function saveFollow(form) {
  const visit = findVisit(form.dataset.id);
  const note = form.elements.note.value.trim();
  if (!visit || visit.followDone) return;
  if (!note) {
    notify('请填写回访结果');
    return;
  }
  const changed = {...visit, followDone: true, followNote: note};
  if (!commit({...state, visits: state.visits.map(item => item === visit ? changed : item), pending: pendingWith('follow', visit.id)})) return;
  closeDialog();
  render();
  notify('回访已完成');
  if (state.address) scheduleSync(0);
}

function renderSyncStatus() {
  const count = state.pending.length;
  syncStatus.textContent = !state.address ? '本机模式' : syncing ? '同步中…' :
    syncFailure ? '同步失败' : count ? '待同步 ' + count : state.lastSync ? '已同步' : '同步设置';
}

function syncSettings() {
  if (readError) return;
  showDialog('跨端同步', '<p class="meta">接入支持森屿小程序接口的 HTTPS 服务后，可同步出诊、照片与回访。录音留存在本机。</p>' +
    '<p class="space">' + (state.pending.length ? '待同步操作：' + state.pending.length : '暂无待同步操作') + '</p>' +
    '<p class="meta" id="sync-description"></p><form id="sync-form">' +
    '<label class="field space"><span>服务地址</span><input name="address" type="url" placeholder="https://…" autocomplete="off" value="' + h(state.address) + '"></label>' +
    '<label class="field"><span>访问令牌（服务要求时填写）</span><input type="password" name="token" autocomplete="off" value="' + h(state.token) + '"></label>' +
    '<p class="meta">保存并同步会把本机待同步记录发送到所填服务。</p>' +
    '<div class="actions"><button type="submit" class="primary">保存并同步</button>' +
    (state.address ? button('停用同步', 'disable-sync') : '') + button('关闭', 'close') + '</div></form>');
  refreshSyncDialog();
}

function refreshSyncDialog() {
  const form = dialog.querySelector('#sync-form');
  if (!dialog.open || !form) return;
  dialog.querySelector('#sync-description').textContent = syncing ? '正在联系服务器…' : syncFailure ||
    (state.lastSync ? '上次成功：' + new Date(state.lastSync).toLocaleString('zh-CN') : '尚未同步');
  for (const control of form.querySelectorAll('input, button[type=submit], [data-action=disable-sync]')) control.disabled = syncing;
}

function applySyncSettings(form) {
  if (syncing) return;
  const candidate = form.elements.address.value.trim();
  let address;
  try {
    const url = new URL(candidate);
    if (url.protocol !== 'https:' || url.username || url.password || url.search || url.hash || !url.hostname ||
      url.hostname === 'appassets.androidplatform.net') throw new Error();
    address = url.href.replace(/\/+$/, '');
  } catch {
    notify('请输入有效的 HTTPS 服务地址');
    return;
  }
  const token = form.elements.token.value.trim();
  if (/[^\x21-\x7e]/.test(token)) {
    notify('访问令牌中包含无效字符');
    return;
  }
  if (!commit({...state, address, token, lastSync: address === state.address ? state.lastSync : ''})) return;
  syncFailure = '';
  if (page === 'visit') render();
  sync();
}

function disableSync() {
  if (syncing || !commit({...state, address: '', token: '', lastSync: ''})) return;
  clearTimeout(syncTimer);
  syncFailure = '';
  closeDialog();
  render();
  notify('已切换为本机模式');
}

function scheduleSync(delay = 1500) {
  if (!state.address || readError || syncing) return;
  clearTimeout(syncTimer);
  syncTimer = setTimeout(sync, delay);
}

function request(op, arg = '') {
  return new Promise((resolve, reject) => {
    const id = crypto.randomUUID();
    requests.set(id, {resolve, reject});
    native.sync(id, state.address, state.token, op, typeof arg === 'string' ? arg : JSON.stringify(arg));
  });
}

function remotePhoto(value) {
  const result = photoSource(value);
  return result.startsWith('https://') ? result : '';
}

function normalizeVisit(visit) {
  if (!visit || typeof visit !== 'object' || !text(visit.id).trim() || !/^\d{4}-\d{2}-\d{2}/.test(text(visit.date))) {
    throw new Error('服务器记录缺少有效的编号或出诊日期');
  }
  const fields = ['id', 'owner', 'phone', 'address', 'animal', 'symptoms', 'diagnosis', 'followNote'];
  const output = Object.fromEntries(fields.map(key => [key, text(visit[key])]));
  return {...output, date: visit.date.slice(0, 10), followDate: text(visit.followDate).slice(0, 10),
    followDone: visit.followDone === true || visit.followDone === 1 || visit.followDone === 'true',
    fee: Number(visit.fee) || 0,
    drugs: Array.isArray(visit.drugs) ? visit.drugs.filter(drug => drug && typeof drug === 'object').map(drug =>
      ({id: text(drug.id), name: text(drug.name), unit: text(drug.unit), quantity: Number(drug.quantity) || 0})) : [],
    photos: Array.isArray(visit.photos) ? visit.photos.map(remotePhoto).filter(Boolean) : []};
}

async function readRemote() {
  const data = await request('read');
  if (!data || !Array.isArray(data.visits)) throw new Error('服务没有返回小程序所需的出诊列表');
  return new Map(data.visits.map(raw => {
    const visit = normalizeVisit(raw);
    return [visit.id, visit];
  }));
}

async function outgoingVisit(visit) {
  const {audio, photos, ...data} = visit;
  const urls = [];
  for (const photo of photos) {
    if (/^[a-f0-9-]{36}\.jpg$/.test(photo)) {
      const result = await request('photo', photo);
      const url = remotePhoto(result.url);
      if (!url) throw new Error('服务器没有返回有效的照片地址');
      urls.push(text(result.url).startsWith('/api/photos/') ? result.url : url);
    } else {
      urls.push(photo);
    }
  }
  return {...data, photos: urls};
}

async function sync() {
  if (readError || !state.address || syncing) return;
  clearTimeout(syncTimer);
  syncing = true;
  syncFailure = '';
  renderSyncStatus();
  refreshSyncDialog();
  try {
    let remote = await readRemote();
    const batch = [...state.pending].sort((a, b) => Number(a.type === 'follow') - Number(b.type === 'follow'));
    for (const job of batch) {
      const visit = findVisit(job.id);
      const existing = remote.get(job.id);
      if (!visit) continue;
      if (job.type === 'visit' && !existing) {
        await request('write', {type: 'visit', data: await outgoingVisit(visit)});
        remote = await readRemote();
        if (!remote.has(job.id)) throw new Error('服务器尚未确认收到出诊记录');
      } else if (job.type === 'follow' && (!existing || !existing.followDone || existing.followNote !== visit.followNote)) {
        await request('write', {type: 'follow', data: {id: job.id, followNote: visit.followNote}});
        remote = await readRemote();
        const confirmed = remote.get(job.id);
        if (!confirmed?.followDone || confirmed.followNote !== visit.followNote) throw new Error('服务器尚未确认回访结果');
      }
    }
    const sent = new Set(batch);
    const pending = state.pending.filter(job => !sent.has(job));
    const protectedIds = new Set(pending.map(job => job.id));
    const visits = new Map(state.visits.map(visit => [visit.id, visit]));
    for (const [id, serverVisit] of remote) {
      if (protectedIds.has(id)) continue;
      const local = visits.get(id);
      if (local?.audio) serverVisit.audio = local.audio;
      if (local?.photos.some(photo => /^[a-f0-9-]{36}\.jpg$/.test(photo))) serverVisit.photos = local.photos;
      visits.set(id, serverVisit);
    }
    if (!commit({...state, visits: [...visits.values()], pending, lastSync: new Date().toISOString()})) {
      throw new Error('同步结果无法保存到本机');
    }
    if (page === 'records' || page === 'clients') screen.querySelector('#results').innerHTML = searchResults();
    else if (page !== 'visit') render();
    if (dialog.querySelector('#sync-form')) notify('同步完成');
  } catch (err) {
    syncFailure = err.message || '同步失败，记录仍保存在本机';
  } finally {
    syncing = false;
    renderSyncStatus();
    refreshSyncDialog();
    if (!syncFailure && state.pending.length) scheduleSync(0);
  }
}

function refreshMedia() {
  if (page !== 'visit') return;
  screen.querySelector('#voice-actions').innerHTML = voiceActions();
  screen.querySelector('#photo-actions').innerHTML = photoActions();
  screen.querySelector('[type=submit]').disabled = recording || mediaPending;
}

function selectPhoto(camera) {
  const limit = 6 - state.draft.photos.length;
  if (limit <= 0 || mediaPending || recording) return;
  mediaPending = true;
  if (!commit()) {
    mediaPending = false;
    return;
  }
  refreshMedia();
  native.photo(camera, limit);
}

window.senyuEvent = (type, payload) => {
  if (type === 'sync') {
    const job = requests.get(payload.id);
    if (!job) return;
    requests.delete(payload.id);
    if (payload.error) job.reject(new Error(payload.error));
    else job.resolve(payload.body);
  } else if (type === 'photos') {
    mediaPending = false;
    if (payload.length && state.draft) {
      state.draft.photos = [...state.draft.photos, ...payload].slice(0, 6);
      commit();
      if (page !== 'visit') go('visit');
    }
    refreshMedia();
  } else if (type === 'recording') {
    recording = true;
    refreshMedia();
  } else if (type === 'audio') {
    recording = false;
    if (payload && state.draft) {
      state.draft.audio = payload;
      if (commit()) notify('录音已保存');
    }
    refreshMedia();
  } else if (type === 'error') {
    notify(payload);
  }
};

document.addEventListener('click', event => {
  const control = event.target.closest('button[data-action]');
  if (!control) return;
  const {action, id, to} = control.dataset;
  switch (action) {
    case 'go': go(id || to); break;
    case 'detail': detail(id); break;
    case 'client': clientDetail(id); break;
    case 'follow': followDialog(id); break;
    case 'close': closeDialog(); break;
    case 'settings': syncSettings(); break;
    case 'disable-sync': disableSync(); break;
    case 'period': period = id; render(); break;
    case 'drug': {
      const drug = medicines.find(item => item.id === id);
      if (!drug) break;
      const drugs = state.draft.drugs;
      state.draft.drugs = drugs.some(item => item.id === id) ? drugs.filter(item => item.id !== id) : [...drugs, {...drug, quantity: 1}];
      screen.querySelector('#drug-choices').innerHTML = drugChoices();
      updateDraft();
      break;
    }
    case 'camera':
    case 'gallery': selectPhoto(action === 'camera'); break;
    case 'preview': {
      const previous = dialog.open ? dialog.innerHTML : '';
      showDialog('现场照片', '<img class="large-photo" src="' + h(id) + '" alt="现场照片">' +
        '<div class="actions">' + button(previous ? '返回详情' : '关闭', previous ? 'return-preview' : 'close') + '</div>');
      dialog.previewReturn = previous;
      break;
    }
    case 'return-preview': dialog.innerHTML = dialog.previewReturn; break;
    case 'remove-photo':
      state.draft.photos.splice(Number(id), 1);
      commit();
      refreshMedia();
      break;
    case 'record': if (!mediaPending) native.record(); break;
    case 'stop': native.stop(); break;
    case 'play': native.play(id); break;
    case 'remove-audio':
      state.draft.audio = '';
      commit();
      refreshMedia();
      break;
  }
});

function handleInput(event) {
  const input = event.target;
  if (input.id === 'search') {
    filters[page] = input.value;
    screen.querySelector('#results').innerHTML = searchResults();
  } else if (input.dataset.field && state.draft) {
    state.draft[input.dataset.field] = input.value;
    updateDraft();
  } else if (input.dataset.dose && state.draft) {
    const drug = state.draft.drugs.find(item => item.id === input.dataset.dose);
    if (drug) drug.quantity = input.value;
    updateDraft();
  }
}
document.addEventListener('input', handleInput);
document.addEventListener('change', handleInput);
document.addEventListener('submit', event => {
  event.preventDefault();
  if (readError) return;
  if (event.target.id === 'visit-form') saveVisit();
  else if (event.target.id === 'follow-form') saveFollow(event.target);
  else if (event.target.id === 'sync-form') applySyncSettings(event.target);
});
document.addEventListener('visibilitychange', () => {
  if (document.hidden && state.draft) commit();
});

window.senyuBack = () => {
  if (dialog.open) {
    if (dialog.querySelector('[data-action=return-preview]')) dialog.innerHTML = dialog.previewReturn;
    else closeDialog();
    return true;
  }
  if (page === 'home') return false;
  go(page === 'medicines' || page === 'stats' ? returnPage : 'home');
  return true;
};
window.senyuResume = () => scheduleSync();
render();
scheduleSync();
