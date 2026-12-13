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
      const details = h('pre', {style:'white-space:pre-wrap;overflow-wrap:anywhere'}, '');
      const miot = h('pre', {style:'white-space:pre-wrap;overflow-wrap:anywhere'}, '');
      const load = h('button', {type:'button',class:'btn'}, tr('刷新', 'Refresh'));
      const toggle = h('button', {type:'button',class:'btn'}, tr('启用', 'Enable'));
      const pair = h('button', {type:'button',class:'btn',hidden:true,disabled:true}, tr('米家配对','Mi Home pairing'));
      const note = h('p',{},tr('仅限自有设备测试。启用后附近设备可读取传感器；重启关闭，不支持米家绑定。','Local test only. Nearby clients can read sensor data when enabled. Off after reboot; no Mi Home pairing.'));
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
        details.textContent=[
          tr('生命周期','Lifecycle')+': '+s.lifecycle,
          tr('最低可用 RAM','Minimum free RAM')+': '+s.min_heap+' B',
          tr('可用 IRAM','Free IRAM')+': '+s.free_iram+' B',
          tr('启动 / 回收次数','Starts / stops')+': '+s.starts+' / '+s.stops,
          tr('启动前 → 后','Before → after start')+': '+s.heap_before_start+' → '+s.heap_after_start+' B',
          tr('回收前 → 后','Before → after stop')+': '+s.heap_before_stop+' → '+s.heap_after_stop+' B',
          tr('Host 剩余栈','Host stack margin')+': '+s.host_stack_free+' B',
          tr('天气等待 / 运行','Weather wait / busy')+': '+s.weather_wait+' / '+s.weather_busy
        ].join('\n');
      }
      async function refresh(){
        const ble=await command('ble_lab.get');
        render(ble);
        if(!caps.mi_home_adapter_diagnostics)return;
        const state=await command('mi_home.get');
        pair.hidden=!state.pairing_supported;
        pair.disabled=!state.pairing_supported||!ble.ready||!state.registration_known||state.registered||state.pairing_window;
        if(state.pairing_supported)note.textContent=tr('启用后等待蓝牙就绪，再开启两分钟米家配对窗口。资源不足时暂停，重启关闭。','Enable, wait until BLE is ready, then open a two-minute Mi Home pairing window. Paused under resource pressure; off after reboot.');

        miot.textContent=[
          state.pairing_supported?tr('米家协议层：授权 SDK','Mi Home adapter: authorized SDK'):tr('米家协议层：等待授权 SDK','Mi Home adapter: authorized SDK required'),
          ...(state.pairing_supported?[
            state.registration_known?(state.registered?tr('已注册','Registered'):tr('未注册','Unregistered')):tr('注册状态未知','Registration unknown'),
            state.pairing_window?tr('配对窗口已开启','Pairing window open'):tr('配对窗口已关闭','Pairing window closed'),
            tr('SDK 已接收上报','SDK accepted reports')+': '+state.reports_accepted,
            'SDK error '+state.sdk_error
          ]:[]),
          state.profile_configured?tr('已配置属性实例','Property profile configured'):tr('未配置产品实例','No product profile'),
          ...state.properties.map(p=>p.name+': '+(p.valid?p.value+' '+p.unit:tr('无有效数据','Unavailable'))+
            (p.siid?' ['+p.siid+'/'+p.piid+']':''))
        ].join('\n');
      }
      load.onclick=()=>run(load,refresh);
      pair.onclick=()=>run(pair,async()=>{
        await command('mi_home.pair');
        toast(tr('已请求配对，稍后刷新确认','Pairing requested; refresh to confirm'));
        await refresh();
      });
      toggle.onclick=()=>run(toggle,async()=>{
        render(await command('ble_lab.set',{enabled:!enabled}));
        toast(tr('状态已更新，稍后刷新','Updated; refresh shortly'));
      });
      page.append(h('section',{class:'card stack',id:'g3BleLab'},
        h('h2',{},tr('BLE 与内存调度实验','BLE and memory lab')),
        note,summary,details,miot,h('div',{class:'form-actions'},toggle,pair,load)));
      load.click();
    };
    return start.call(this,device);
  };
})();
