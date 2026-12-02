// nx500ex 웹 원격. 서버 API 는 bin/nxweb (tools/nxweb/nxweb.c) 참고.
const $ = s => document.querySelector(s);
const W = 720, H = 480;

// 탭
document.querySelectorAll('nav button').forEach(b => b.onclick = () => {
  document.querySelectorAll('nav button').forEach(x => x.classList.toggle('on', x === b));
  document.querySelectorAll('.tab').forEach(t => t.classList.toggle('on', t.id === b.dataset.tab));
  if (b.dataset.tab === 'gallery' && !$('#grid').children.length) loadGallery();
  if (b.dataset.tab === 'actions' && !$('#alist').children.length) loadActions();
});

// 라이브 뷰: NV12 -> RGBA. 풀 레인지 (0~255) 와 비디오 레인지 (16~235) 둘 다 지원
const cv = $('#lv'), ctx = cv.getContext('2d');
const img = ctx.createImageData(W, H);
let frames = 0, lastFps = Date.now(), fps = 0, busy = false;
function nv12ToRgba(buf, low, full) {
  const yw = low ? W / 2 : W, yh = low ? H / 2 : H;
  const Y = new Uint8Array(buf, 0, yw * yh), UV = new Uint8Array(buf, yw * yh);
  const d = img.data;
  const ys = full ? 1.0 : 1.164, yo = full ? 0 : 16;
  for (let y = 0; y < H; y++) {
    const yrow = low ? (y >> 1) * yw : y * W;
    const uvrow = (y >> 1) * W;           // UV 는 늘 360x240 (가로 720 바이트)
    for (let x = 0; x < W; x++) {
      const yy = ys * (Y[yrow + (low ? x >> 1 : x)] - yo);
      const ui = uvrow + (x & ~1);
      const u = UV[ui] - 128, v = UV[ui + 1] - 128;
      const i = (y * W + x) * 4;
      let r = yy + 1.596 * v, g = yy - 0.391 * u - 0.813 * v, b = yy + 2.018 * u;
      d[i] = r < 0 ? 0 : r > 255 ? 255 : r;
      d[i + 1] = g < 0 ? 0 : g > 255 ? 255 : g;
      d[i + 2] = b < 0 ? 0 : b > 255 ? 255 : b;
      d[i + 3] = 255;
    }
  }
  ctx.putImageData(img, 0, 0);
}
// 라이브 뷰는 기본이 JPEG 스트림 (/lv.mjpg 를 <img> 에 그대로. 원본 NV12 의 1/10 ~ 1/30 크기라 빠르다).
// "원본 (느림)" 을 켜면 예전 방식 (NV12 를 받아 캔버스에 그림). 탭이 가려지거나 멈춤이면 스트림을 끊는다 (카메라가 쉬게).
const lvimg = $('#lvimg');
let streamUrl = '';
function wantStream() { return !$('#rawlv').checked && !$('#pause').checked && !document.hidden && $('#live').classList.contains('on'); }
function syncStream() {
  const raw = $('#rawlv').checked;
  cv.classList.toggle('hidden', !raw); lvimg.classList.toggle('hidden', raw); $('#fullrangel').classList.toggle('hidden', !raw);
  const url = wantStream() ? ('/lv.mjpg?fps=' + ($('#lowq').checked ? '15&s=2&q=50' : '10&q=60')) : '';
  if (url === streamUrl) return;
  streamUrl = url;
  lvimg.src = url ? url + '&t=' + Date.now() : '';
  if (!raw) $('#lvinfo').textContent = url ? ($('#lowq').checked ? '스트림 360x240' : '스트림 720x480') : '멈춤';
}
['#rawlv', '#pause', '#lowq'].forEach(id => $(id).addEventListener('change', syncStream));
document.addEventListener('visibilitychange', syncStream);
document.querySelectorAll('nav button').forEach(b => b.addEventListener('click', syncStream));
lvimg.onerror = () => { if (streamUrl) { streamUrl = ''; $('#lvinfo').textContent = '스트림 끊김, 다시 연결'; setTimeout(syncStream, 1500); } };

async function lvLoop() {
  for (;;) {
    if (!$('#rawlv').checked) {           // 스트림 방식: 화면 글자만 가끔 받아 온다
      if (streamUrl) { try { await fetchOsd(); } catch (e) {} }
      await sleep(300); continue;
    }
    if ($('#pause').checked || busy) { await sleep(200); continue; }
    busy = true;
    const low = $('#lowq').checked;
    const t0 = Date.now();
    try {
      const r = await fetch('/lv' + (low ? '?low=1' : ''), { cache: 'no-store' });
      if (r.status === 200) {
        const buf = await r.arrayBuffer();
        if (buf.byteLength === (low ? W * H / 4 * 3 : W * H * 3 / 2)) {
          nv12ToRgba(buf, low, $('#fullrange').checked);
          frames++;
        }
      } else {
        $('#lvinfo').textContent = '라이브 뷰 없음 (촬영 화면인지 확인)';
        await sleep(700);
      }
    } catch (e) { $('#lvinfo').textContent = '연결 끊김'; await sleep(1000); }
    try { await fetchOsd(); } catch (e) {}
    const now = Date.now();
    if (now - lastFps >= 1000) { fps = frames * 1000 / (now - lastFps); frames = 0; lastFps = now; }
    $('#lvinfo').textContent = `${fps.toFixed(1)} fps, ${now - t0} ms${low ? ', 저화질' : ''}`;
    busy = false;
  }
}
const sleep = ms => new Promise(r => setTimeout(r, ms));

// 화면 글자 (OSD): /osd 의 RLE ([u32 건너뜀][u32 개수][BGRA...]) 를 투명 캔버스에 그린다. 라이브 뷰 루프가 0.6 초마다 같이 받는다
// (따로 루프를 돌리면 라이브 뷰가 쉬지 않고 요청해 OSD 차례가 오지 않았다, 2026-10-26)
const ocv = $('#osd'), octx = ocv.getContext('2d');
const oimg = octx.createImageData(W, H);
let lastOsd = 0;
async function fetchOsd() {
  if (!$('#showosd').checked) { if (ocv.style.display !== 'none') { octx.clearRect(0, 0, W, H); ocv.style.display = 'none'; } return; }
  ocv.style.display = '';
  if (Date.now() - lastOsd < 700) return;
  lastOsd = Date.now();
  const r = await fetch('/osd', { cache: 'no-store' });
  if (r.status !== 200) { octx.clearRect(0, 0, W, H); return; }   // 화면 끄기 중 (204) 에는 겹칠 것이 없다
  const b = new Uint8Array(await r.arrayBuffer());
  const dv = new DataView(b.buffer);
  const d = oimg.data; d.fill(0);
  let p = 0, pix = 0;
  while (p + 8 <= b.length) {
    const skip = dv.getUint32(p, true), run = dv.getUint32(p + 4, true); p += 8;
    pix += skip;
    for (let i = 0; i < run && p + 4 <= b.length; i++, pix++, p += 4) {
      const o = pix * 4;
      d[o] = b[p + 2]; d[o + 1] = b[p + 1]; d[o + 2] = b[p]; d[o + 3] = b[p + 3];
    }
  }
  octx.putImageData(oimg, 0, 0);
}

// 키
async function key(k, a) { try { await fetch(`/key?k=${k}&a=${a || 'click'}`); } catch (e) {} }
document.querySelectorAll('#pad button[data-key]').forEach(b => b.onclick = () => key(b.dataset.key, b.dataset.act || 'click'));
$('#s1hold').onclick = () => key('s1', 'push');
$('#s1rel').onclick = () => key('s1', 'release');
$('#shoot').onclick = async () => { await key('s1', 'push'); await sleep(700); await key('s2', 'click'); await sleep(300); await key('s1', 'release'); };

// 라이브 뷰를 누르면 그 자리에 터치 (터치 AF 등). 캔버스 표시 크기를 카메라 화면 720x480 으로 환산
$('#view').onclick = e => {
  const r = ($('#rawlv').checked ? cv : lvimg).getBoundingClientRect();
  const x = Math.round((e.clientX - r.left) * W / r.width), y = Math.round((e.clientY - r.top) * H / r.height);
  if (x < 0 || y < 0 || x >= W || y >= H) return;
  fetch(`/touch?x=${x}&y=${y}`).catch(() => {});
  $('#lvinfo').textContent = `터치 ${x}, ${y}`;
};

// 상태
async function statusLoop() {
  for (;;) {
    try {
      const s = await (await fetch('/status', { cache: 'no-store' })).json();
      const up = parseFloat(s.uptime || '0');
      $('#status').textContent = `${s.ip || ''}  모드 ${s.mode || '?'}  드라이브 ${s.drive || '?'}  배터리 ${s.bat || '?'}${s.charging === '1' ? ' 충전' : ''}  ${s.hevc === 'ON' ? '녹화 중' : ''}  켜진 지 ${Math.floor(up / 60)}분`;
    } catch (e) { $('#status').textContent = '연결 끊김'; }
    await sleep(2000);
  }
}

// 사진. 작은 그림은 파일 안의 미리보기 (?thumb=1: JPG 는 EXIF, SRW 는 320x216 내장 JPEG), 누르면 1/8 크기 미리보기 (?preview=1, 810x540 쯤).
// 원본은 "원본 내려받기" 로만 받는다 (SRW 한 장 35 MB 쯤)
let glist = [], gidx = -1, bigTimer = 0;
function showBig(i) {
  if (i < 0 || i >= glist.length) return;
  gidx = i;
  const f = glist[i], isVid = /\.mp4$/i.test(f.n);
  // 먼저 1/8 (810x540, 1초쯤) 을 보이고, 넓은 화면 (PC) 이면 0.6초 머문 뒤 1/4 (1620x1080, 2초쯤) 을 받아 바꿔 끼운다
  // (2026-12-02 사용자: PC 에서 작다. 빨리 넘길 때는 큰 것을 받지 않아 카메라가 밀리지 않는다)
  clearTimeout(bigTimer);
  const big = $('#big'), url = `/dcim/${f.n}`;
  big.src = isVid ? '' : `${url}?preview=1`;
  if (!isVid && window.innerWidth * (window.devicePixelRatio || 1) > 1000) {
    bigTimer = setTimeout(() => {
      const im = new Image();
      im.onload = () => { if (gidx === i && !$('#viewer').classList.contains('hidden')) big.src = im.src; };
      im.src = `${url}?preview=2`;
    }, 600);
  }
  $('#bigname').textContent = `${f.n}  (${(f.s / 1048576).toFixed(1)} MB)  ${i + 1} / ${glist.length}`;
  $('#dl').href = `/dcim/${f.n}`; $('#dl').download = f.n.split('/').pop();
  $('#viewer').classList.remove('hidden');
}
async function loadGallery() {
  const list = await (await fetch('/dcim', { cache: 'no-store' })).json();
  glist = list;
  $('#gcount').textContent = `${list.length}장 (최근 200장까지)`;
  const g = $('#grid'); g.innerHTML = '';
  list.forEach((f, i) => {
    const d = document.createElement('div'); d.className = 'it';
    const isVid = /\.mp4$/i.test(f.n);
    d.innerHTML = `${isVid ? `<div style="height:90px;line-height:90px">MP4</div>` : `<img loading="lazy" class="o${f.o || 1}" src="/dcim/${f.n}?thumb=1">`}<div>${f.n.split('/').pop()}<br>${(f.s / 1048576).toFixed(1)} MB</div>`;
    d.dataset.name = f.n;
    d.onclick = () => {
      if (selMode) { d.classList.toggle('sel'); updateSel(); return; }
      showBig(i);
    };
    g.appendChild(d);
  });
}
$('#prev').onclick = () => showBig(gidx - 1);
$('#next').onclick = () => showBig(gidx + 1);
document.addEventListener('keydown', e => {
  if ($('#viewer').classList.contains('hidden')) return;
  if (e.key === 'ArrowLeft') showBig(gidx - 1); else if (e.key === 'ArrowRight') showBig(gidx + 1); else if (e.key === 'Escape') $('#viewer').classList.add('hidden');
});
// 여러 장 고르기: 선택 모드에서 누르면 고르고, 고른 것을 tar 하나로 내려받는다 (/tar?f=a,b,c)
let selMode = false;
function updateSel() {
  const n = document.querySelectorAll('#grid .it.sel').length;
  $('#gdl').textContent = `선택한 ${n}개 내려받기 (tar)`;
  $('#gdl').classList.toggle('hidden', n === 0); $('#gclear').classList.toggle('hidden', n === 0);
}
$('#gsel').onclick = () => {
  selMode = !selMode;
  $('#gsel').textContent = selMode ? '선택 모드 끝' : '선택 모드';
  $('#ghint').classList.toggle('hidden', !selMode);
  document.querySelectorAll('#grid .it').forEach(d => { d.classList.toggle('selmode', selMode); if (!selMode) d.classList.remove('sel'); });
  updateSel();
};
$('#gclear').onclick = () => { document.querySelectorAll('#grid .it.sel').forEach(d => d.classList.remove('sel')); updateSel(); };
$('#gdl').onclick = () => {
  const names = Array.from(document.querySelectorAll('#grid .it.sel')).map(d => d.dataset.name);
  if (!names.length) return;
  window.location.href = '/tar?f=' + encodeURIComponent(names.join(','));
};
$('#greload').onclick = loadGallery;
$('#close').onclick = () => $('#viewer').classList.add('hidden');

// 동작 (scripts/actions.list: 이름|표시)
async function loadActions() {
  const txt = await (await fetch('/actions', { cache: 'no-store' })).text();
  const a = $('#alist'); a.innerHTML = '';
  for (const line of txt.split('\n')) {
    if (!line || line.startsWith('#')) continue;
    const [name, label] = line.split('|');
    if (!name || name === 'none' || name === 't_web') continue;   // 없음, 웹 원격 끄기 (자기 자신) 는 뺀다
    const b = document.createElement('button'); b.textContent = label || name;
    b.onclick = () => fetch(`/run?s=${name}`);
    a.appendChild(b);
  }
}

syncStream(); lvLoop(); statusLoop();
