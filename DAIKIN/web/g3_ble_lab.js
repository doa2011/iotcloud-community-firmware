// Experimental extension injected only into the locked G3 frontend.
(() => {
  const start = UI.start;
  UI.start = function (device) {
    const capabilities = device.capabilities;
    device.capabilities = function (caps) {
      capabilities?.call(this, caps);
      const page = document.querySelector('[data-settings-page="device"]');
      if (!caps.ble_lab_supported || !page || page.querySelector('#g3BleLab')) return;
      const {h, run, toast} = UI;
      const tr = (zh, en) => I18N.lang === 'en' ? en : zh;
      const summary = h('p', {}, tr('尚未读取状态', 'Status not loaded'));
      const load = h('button', {type:'button',class:'btn'}, tr('刷新', 'Refresh'));
      const toggle = h('button', {type:'button',class:'btn'}, tr('启用', 'Enable'));
      let enabled = false;
      function render(s) {
        enabled = !!s.enabled;
        toggle.textContent=enabled?tr('停用','Disable'):tr('启用','Enable');
        summary.textContent=[
          enabled?tr('已请求启用','Enabled request'):tr('已关闭','Disabled'),
          s.ready?tr('蓝牙就绪','BLE ready'):tr('等待就绪','Not ready'),
          s.advertising?tr('正在广播','Advertising'):tr('未广播','Not advertising'),
          'RAM '+s.free_heap+' / '+s.largest_block+' B',
          'Error '+s.error
        ].join(' · ');
      }
      load.onclick=()=>run(load,async()=>render(await command('ble_lab.get')));
      toggle.onclick=()=>run(toggle,async()=>{
        render(await command('ble_lab.set',{enabled:!enabled}));
        toast(tr('状态已更新，稍后刷新','Updated; refresh shortly'));
      });
      page.append(h('section',{class:'card stack',id:'g3BleLab'},
        h('h2',{},tr('BLE 实验（第一阶段）','BLE lab (phase 1)')),
        h('p',{},tr('仅限自有设备测试。启用后附近设备可读取传感器；重启关闭，不支持米家绑定。','Local test only. Nearby clients can read sensor data when enabled. Off after reboot; no Mi Home pairing.')),
        summary,h('div',{class:'form-actions'},toggle,load)));
      load.click();
    };
    return start.call(this,device);
  };
})();
