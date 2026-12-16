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
        const reasons = {
          disabled:tr('已关闭','Disabled'),
          wifi_not_stable:tr('等待 Wi-Fi 稳定','Waiting for stable Wi-Fi'),
          g3_busy:tr('G3 正在执行其他任务','G3 busy'),
          command_memory_reserved:tr('命令执行预留内存','Command memory reserved'),
          weather_reserved:tr('天气更新占用','Weather reserved'),
          low_heap:tr('可用内存不足','Insufficient free heap'),
          fragmented_heap:tr('连续内存块不足','Insufficient contiguous heap'),
          low_memory_retry_headroom:tr('等待额外内存余量，防止重复启停','Waiting for extra heap before retry'),
          low_memory_cooldown:tr('低内存回收后冷却','Low-memory recovery cooldown'),
          quiet_wait:tr('等待空闲稳定','Waiting for quiet interval'),
          allowed:tr('满足启动或运行条件','Admitted')
        };
        const reason=reasons[s.admission_reason]||s.admission_reason||'—';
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
          tr('调度状态','Admission')+': '+reason,
          ...(s.last_reclaim_reason?[
            tr('最近回收原因','Last reclaim reason')+': '+(reasons[s.last_reclaim_reason]||s.last_reclaim_reason),
            tr('回收触发内存：可用 / 最大块','Reclaim trigger: free / largest')+': '+s.last_reclaim_heap+' / '+s.last_reclaim_block+' B'
          ]:[]),
          tr('调度采样：可用 / 最大块','Admission sample: free / largest')+': '+s.admission_heap+' / '+s.admission_block+' B',
          tr('启动门槛：可用 / 最大块','Start minimum: free / largest')+': '+s.start_heap+' / '+s.start_block+' B',
          tr('运行门槛：可用 / 最大块','Run minimum: free / largest')+': '+s.run_heap+' / '+s.run_block+' B',
          tr('经典蓝牙内存释放返回码','Classic BT release result')+': '+s.classic_release_rc,
          tr('经典蓝牙释放前 → 后','Classic BT release free heap before → after')+': '+s.classic_heap_before+' → '+s.classic_heap_after+' B',
          tr('最大块：释放前 → 后','Largest block before → after')+': '+s.classic_block_before+' → '+s.classic_block_after+' B',
          tr('蓝牙动态内存已回收','BLE dynamic memory settled')+': '+s.memory_settled,
          tr('最低可用 RAM','Minimum free RAM')+': '+s.min_heap+' B',
          tr('可用 IRAM','Free IRAM')+': '+s.free_iram+' B',
          tr('启动 / 回收次数','Starts / stops')+': '+s.starts+' / '+s.stops,
          tr('启动前 → 后','Before → after start')+': '+s.heap_before_start+' → '+s.heap_after_start+' B',
          tr('回收前 → 后','Before → after stop')+': '+s.heap_before_stop+' → '+s.heap_after_stop+' B',
          tr('Host 剩余栈','Host stack margin')+': '+s.host_stack_free+' B',
          tr('天气等待 / 运行','Weather wait / busy')+': '+s.weather_wait+' / '+s.weather_busy,
          tr('相册模式暂停天气请求','Album defers weather requests')+': '+s.weather_album_deferred,
          tr('命令等待内存','Command memory wait')+': '+s.command_memory_wait,
          ...(s.reminder_payload_bytes===undefined?[]:[
            tr('提醒记录实际载荷','Reminder record payload')+': '+s.reminder_payload_bytes+' B',
            tr('摄像头任务 / 回收次数','Camera worker / reclaims')+': '+s.relay_worker_running+' / '+s.relay_worker_reclaims,
            tr('状态缓存 / JSON 已用','Status cache / JSON used')+': '+s.status_cache_bytes+' / '+s.status_json_used+' B'
          ])
        ].join('\n');
      }
      async function refresh(){
        const ble=await command('ble_lab.get');
        render(ble);
        if(!caps.mi_home_adapter_diagnostics)return;
        const state=await command('mi_home.get');
        pair.hidden=!state.pairing_supported;
        pair.disabled=!state.pairing_supported||!ble.ready||!state.registration_known||state.registered||state.pairing_window;
        if(state.backend==='community_research')note.textContent=tr('自有设备非商业实验，仅上报温湿度、CO₂、PM2.5 折算 AQI 和估算 TVOC。启用并等待就绪后开启配对窗口；重启关闭。','Noncommercial test on your own device. Temperature, humidity, CO₂, estimated AQI and TVOC reporting only. Enable, wait, then open pairing. Off after reboot.');
        else if(state.pairing_supported)note.textContent=tr('启用后等待蓝牙就绪，再开启两分钟米家配对窗口。资源不足时暂停，重启关闭。','Enable, wait until BLE is ready, then open a two-minute Mi Home pairing window. Paused under resource pressure; off after reboot.');

        miot.textContent=[
          state.backend==='community_research'?tr('米家协议层：社区只读实验','Mi Home adapter: community read-only research'):state.pairing_supported?tr('米家协议层：授权 SDK','Mi Home adapter: authorized SDK'):tr('米家协议层：等待授权 SDK','Mi Home adapter: authorized SDK required'),
          ...(state.pairing_supported?[
            state.registration_known?(state.registered?tr('已注册','Registered'):tr('未注册','Unregistered')):tr('注册状态未知','Registration unknown'),
            state.pairing_window?tr('配对窗口已开启','Pairing window open'):tr('配对窗口已关闭','Pairing window closed'),
            tr('SDK 已接收上报','SDK accepted reports')+': '+state.reports_accepted,
            'SDK error '+state.sdk_error
          ]:[]),
          state.profile_configured?tr('已配置属性实例','Property profile configured'):tr('未配置产品实例','No product profile'),
          ...state.properties.map(p=>p.name+': '+(p.valid?Number(p.value).toLocaleString('en-US',{maximumFractionDigits:2,useGrouping:false})+' '+p.unit:tr('无有效数据','Unavailable'))+
            (p.siid?' ['+p.siid+'/'+p.piid+']':'')+(p.mapped_unit?' → '+(p.mapped_value??'—')+' '+p.mapped_unit:''))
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
