'use strict';

const $ = selector => document.querySelector(selector);
const all = selector => document.querySelectorAll(selector);

function menu(open) {
  $('#links').classList.toggle('open', open);
  $('.hamburger').setAttribute('aria-expanded', String(open));
}
$('.hamburger').onclick = () => menu(!$('#links').classList.contains('open'));
document.addEventListener('click', e => {
  if (!e.target.closest('.hamburger')) menu(false);
});
document.addEventListener('keydown', e => {
  if (e.key === 'Escape' && $('#links').classList.contains('open')) {
    menu(false);
    $('.hamburger').focus();
  }
});

for (let n = 0; n < 40; ++n) {
  const a = n / 39;
  const strand = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  strand.setAttribute('d', [
    'M-20', 554 + 181*a, 'C350', 712 + 96*a, 585, 654 - 178*a,
    831, 501, 'S1320', 791 + 140*a, 1630, 220 + 197*a
  ].join(' '));
  $('#strands').append(strand);
}

const example = __THREAD_EXAMPLE_JSON__;
const winMethod = $('#method').textContent;

function selectButton(selector, selected) {
  for (const button of all(selector))
    button.setAttribute('aria-pressed', String(selected === button));
}

function span(parent, type, text) {
  const el = document.createElement('span');
  el.className = type;
  el.textContent = text;
  parent.append(el);
  return el;
}

function display(step) {
  if (step !== 2) $('#locking').checked = false;
  const locked = $('#locking').checked;
  selectButton('[data-step]', all('[data-step]')[step]);
  const log = $('#log');
  log.replaceChildren();
  let tid;
  const matches = [];
  example.forEach((line, index) => {
    const start = /START tid=(\d+)/.exec(line);
    if (start && (!locked || !tid)) tid = start[1];
    const field = /\btid=(\d+)\b/.exec(line)?.[1];
    if (step && (!line.includes('ERROR') || (step === 2 && (!tid || field !== tid)))) return;
    matches.push(index+1);
    const row = document.createElement('div');
    row.className = step ? 'line hit' : 'line';
    span(row, 'num', String(index+1));
    span(row, 'time', line.slice(0,12));
    const content = span(row, 'text', '');
    for (const token of line.slice(14).split(/(tid=\d+|START|ERROR|INFO|DONE)/)) {
      const style = token.startsWith('tid=') ? 'token' :
        token === 'ERROR' ? 'status' : /^(START|INFO|DONE)$/.test(token) ? 'done' : '';
      span(content, style, token);
    }
    log.append(row);
  });
  $('#count').textContent = matches.length + ' / ' + example.length + ' 行';
  $('#insight').textContent = [
    '第 2 行启动线程 18，第 6 行改由线程 27 重试。先试试搜索 ERROR。',
    '5 条错误里还有启动前的记录，以及线程 182 和旧线程的报错。试试跟踪线程。',
    locked ? '只跟踪首次启动的线程 18。第 7 行被保留，第 8 行属于线程 27。' :
      '跟随最近一次 START。第 5 行属于线程 18，第 8 行属于重试的线程 27。'
  ][step];
}
for (const button of all('[data-step]')) button.onclick = () => display(+button.dataset.step);
$('#locking').onchange = () => display(2);
display(0);

for (const button of all('[data-view]')) {
  button.onclick = () => {
    selectButton('[data-view]', button);
    $('#shot').alt = 'TAT Native · ' + button.firstChild.textContent;
    $('#shot').src = 'assets/' + button.dataset.view + '.webp';
  };
}

for (const button of all('[data-test]')) {
  button.onclick = () => {
    selectButton('[data-test]', button);
    const mac = button.dataset.test === 'mac';
    const [plain, regex] = mac ? [5.066, 11.695] : [201, 245];
    $('.figure strong').textContent = plain;
    $('#literal').textContent = plain + ' ms';
    $('#regex').textContent = regex + ' ms';
    $('#short').style.width = plain / regex * 100 + '%';
    $('#method').textContent = mac
      ? 'Apple M1 实测 · 232.3 MB 合成日志，共 2,000,000 行。搜索「确定开始」，两种方式均命中 20,000 行。文件已加载，取 7 次搜索的中位数。'
      : winMethod;
  };
}

const video = $('#movie video');
$('#watch').onclick = () => {
  $('#movie').showModal();
  video.currentTime = 0;
  video.play().catch(() => { /* Native controls remain available. */ });
};
$('#movie').onclose = () => video.pause();
$('#enlarge').onclick = () => {
  $('#zoomed .caption span').textContent = $('#shot').alt;
  $('#zoomed img').src = $('#shot').src;
  $('#zoomed').showModal();
  $('.scroll').scrollLeft = 0;
};
for (const dialog of all('dialog')) {
  dialog.querySelector('.close').onclick = () => dialog.close();
  dialog.addEventListener('click', e => {
    const b = dialog.getBoundingClientRect();
    if (e.target === dialog && (e.clientX < b.left || e.clientX > b.right ||
        e.clientY < b.top || e.clientY > b.bottom)) dialog.close();
  });
}
$('#deps').onclick = () => { $('.qa details:last-child').open = true; };
