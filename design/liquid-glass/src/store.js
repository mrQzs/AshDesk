// Demo device data shared by the 主页 and 设备列表 artboards. Favorites, pairings and removals live in
// sessionStorage so every artboard in the canvas tab sees the same state; it resets when the tab closes.
window.AshDeskStore = (function () {
  'use strict';

  var KEY = 'ashdesk-demo-devices-v3';
  // busy = someone else is controlling it right now. Network wake needs all three: offline, a recorded
  // network card address (mac) and the peer's 允许网络唤醒本机 (wakeOk).
  // Eight permissions in the program's order: ctl 控制, file 传文件, clip 剪贴板, snd 声音, mic 麦克风,
  // privacy 隐私幕布, fwd 端口转发, reboot 重启.
  var DEVICES = [
    { key: 'a', name: '设计部-工作站', id: '482 113 905', online: true, path: '直连', thumb: 't1', perms: { ctl: true, file: true, clip: true, snd: false, mic: false, privacy: false, fwd: true, reboot: true } },
    { key: 'b', name: '家里的游戏PC', id: '771 204 368', online: true, path: '中转', thumb: 't2', perms: { ctl: true, file: false, clip: true, snd: true, mic: true, privacy: false, fwd: false, reboot: false } },
    { key: 'c', name: 'MacBook-Pro', id: '305 662 019', online: true, path: '直连', thumb: 't3', perms: { ctl: true, file: true, clip: true, snd: true, mic: true, privacy: true, fwd: true, reboot: true } },
    { key: 'd', name: '渲染节点-02', id: '129 840 233', online: false, last: '3 天前', mac: true, wakeOk: true, thumb: 't4', perms: { ctl: true, file: true, clip: false, snd: false, mic: false, privacy: false, fwd: false, reboot: false } },
    { key: 'e', name: '会议室-大屏', id: '560 117 482', online: true, busy: true, path: '直连', thumb: 't5', perms: null },
    { key: 'f', name: '爸妈的电脑', id: '903 551 760', online: false, last: '昨天', mac: true, wakeOk: false, thumb: 't6', perms: { ctl: false, file: false, clip: false, snd: false, mic: false, privacy: false, fwd: false, reboot: false } },
  ];
  // How long this computer keeps trusting each paired device. The canvas pretends today is 2026-12-03.
  var TRUST = {
    a: { kind: 'date', until: '2027-03-02', skipTotp: false },
    b: { kind: 'never', skipTotp: true },
    c: { kind: 'date', until: '2026-12-08', skipTotp: false },
    d: { kind: 'date', until: '2026-11-28', skipTotp: false },
    f: { kind: 'once', skipTotp: false },
  };
  var LAN = [
    // code = the device code it reports; STUDIO-PC is 设计部-工作站 under the name it gives itself.
    { key: 'l1', name: 'STUDIO-PC', id: '192.168.1.23', code: '482 113 905', icon: 'monitor' },
    { key: 'l2', name: '小米笔记本', id: '192.168.1.41', code: '615 309 274', icon: 'laptop' },
    { key: 'l3', name: 'NAS-客厅', id: '192.168.1.20', code: '208 774 615', icon: 'server' },
  ];

  var GROUPS = { a: '公司', b: '家里', c: '公司', d: '公司', e: '公司', f: '家里' };

  function defaults() {
    var perms = {};
    DEVICES.forEach(function (d) { perms[d.key] = d.perms; });
    return { favs: { a: true, b: true }, removed: {}, perms: perms, trust: TRUST, names: {}, groups: GROUPS, groupNames: ['公司', '家里'], added: [], allow: true };
  }

  // Built-in plus user-added devices, with the user's names and groups applied.
  function list() {
    var st = read();
    return DEVICES.concat(st.added).map(function (d) {
      return Object.assign({}, d, { name: st.names[d.key] || d.name, group: st.groups[d.key] || '' });
    });
  }

  var cache = null;
  var listeners = [];

  function notify() {
    listeners.slice().forEach(function (fn) { fn(); });
  }

  function read() {
    if (cache) return cache;
    // Storage can be blocked in a sandboxed preview or hold a value from an older shape:
    // either way this artboard falls back to the defaults and keeps working on its own.
    try {
      var raw = sessionStorage.getItem(KEY);
      cache = Object.assign(defaults(), raw ? JSON.parse(raw) : {});
    } catch (e) {
      cache = defaults();
    }
    return cache;
  }

  function write(patch) {
    cache = Object.assign({}, read(), patch);
    try {
      sessionStorage.setItem(KEY, JSON.stringify(cache));
    } catch (e) {
      // Not shared with the other artboards, but this one still updates.
    }
    notify();
  }

  window.addEventListener('storage', function (e) {
    if (e.key !== KEY) return;
    cache = null;
    notify();
  });

  return {
    DEVICES: DEVICES,
    LAN: LAN,
    TODAY: '2026-12-03',
    list: list,
    read: read,
    write: write,
    subscribe: function (fn) {
      listeners.push(fn);
      return function () { listeners = listeners.filter(function (l) { return l !== fn; }); };
    },
  };
})();
