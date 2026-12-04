// Smart Blink - Wi-Fi setup page look (WiFiManager portal): styles, lamp drawing, texts
#pragma once

static const char PORTAL_HEAD[] = R"SBPORTAL(<style>
:root{--bg:#f3eee5;--card:#fbf8f2;--ink:#24211d;--muted:#7c7468;--line:#e2d9ca}
html,body{background:var(--bg)}
body,.c,h1,h3{font-family:-apple-system,"SF Pro Display","Segoe UI",Roboto,"Helvetica Neue",Arial,sans-serif;color:var(--ink)}
body{margin:0;padding:24px 22px 70px;text-align:center}
.wrap{display:block;max-width:420px;margin:0 auto;text-align:left;position:relative;z-index:1;min-width:0}
h1,h3,.wrap>img{display:none}
.sb-brand{text-align:center;margin:18px 0 18px}
.sb-brand .t{font-weight:200;font-size:40px;letter-spacing:.04em;line-height:1.1}
.sb-brand .t b{font-weight:300}
.sb-brand .by{margin-top:4px;font-weight:300;font-size:14px;color:var(--muted);letter-spacing:.12em}
.sb-hero{color:#8f8574;width:150px;margin:0 auto 22px}
.sb-hero svg,.sb-wm svg{width:100%;height:auto;display:block}
.sb-wm{position:fixed;left:50%;bottom:30px;width:300px;transform:translateX(-50%);color:var(--ink);opacity:.06;pointer-events:none;z-index:0}
.sb-card{background:var(--card);border:1px solid var(--line);border-radius:18px;padding:14px 16px;margin:0 0 6px}
.sb-h2{font-weight:300;font-size:22px;margin:6px 0 14px}
.sb-hint{font-size:12.5px;color:var(--muted);line-height:1.45;margin:12px 2px 0;text-align:center}
form br,.wrap>br,hr{display:none}
form{margin:0}
button,input[type=submit]{background:var(--ink);color:#f7f3ec;border:1px solid var(--ink);border-radius:14px;line-height:3rem;font-size:15px;font-weight:500;letter-spacing:.02em;margin:5px 0;font-family:inherit}
button.g{background:transparent;color:var(--ink)}
label{display:block;font-size:12px;color:var(--muted);margin:12px 2px 5px;letter-spacing:.03em}
input{background:#fff;border:1px solid var(--line);border-radius:12px;padding:12px 13px;font-size:15px;color:var(--ink);margin:0;font-family:inherit}
input::placeholder{color:#b3aa9b}
input[type=checkbox]{width:auto;margin:10px 6px 0 2px;accent-color:var(--ink)}
input[type=checkbox]+label{display:inline;margin:0}
a{color:var(--ink);font-weight:500}
.sb-card>div{display:flex;justify-content:space-between;align-items:center;padding:11px 2px;margin:0;border-bottom:1px solid var(--line);font-size:15px}
.sb-card>div:last-child{border-bottom:0}
.q{opacity:.8;float:none;min-width:0}
.sb-sec{font-size:11px;font-weight:600;letter-spacing:.14em;color:var(--muted);margin:22px 2px 0;text-transform:uppercase}
.sb-small{font-size:11.5px;color:var(--muted);margin:5px 2px 0;line-height:1.4}
.msg{background:var(--card);border:1px solid var(--line);border-radius:18px;padding:22px;text-align:center;color:var(--muted);line-height:1.5;font-size:14px}
.sb-ok{width:64px;height:64px;border-radius:50%;background:#fff;border:1px solid var(--line);margin:4px auto 16px;display:flex;align-items:center;justify-content:center}
.msg .sb-h2{color:var(--ink);margin:0 0 8px}
.sbft{position:fixed;left:0;right:0;bottom:0;padding:14px 0 18px;text-align:center;font-size:11.5px;color:var(--muted);letter-spacing:.03em;background:var(--bg)}
.sbft b{font-weight:600;color:#5d564c}
</style>
<script>
var SB_LAMP='<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 170 212" fill="none" stroke="currentColor" stroke-linejoin="round" stroke-linecap="round"><path d="M138.0,152.4 L156.1,134.3 L157.4,132.9 L158.5,131.5 L159.4,130.0 L160.3,128.4 L161.0,126.7 L161.5,125.0 L161.9,123.2 L162.1,121.4 L162.2,119.6 L162.2,86.6 L161.9,84.0 L160.9,81.6 L159.2,79.5 L158.5,78.5 L158.3,77.3 L158.5,76.2 L159.2,75.2 L160.9,73.1 L161.9,70.6 L162.2,68.1 L162.2,29.0 L161.9,25.8 L161.2,22.6 L159.9,19.6 L158.2,16.8 L156.1,14.4 L13.9,14.4 L11.8,16.8 L10.1,19.6 L8.8,22.6 L8.1,25.8 L7.8,29.0 L7.8,68.1 L8.1,70.6 L9.1,73.1 L10.8,75.2 L11.5,76.2 L11.7,77.3 L11.5,78.5 L10.8,79.5 L9.1,81.6 L8.1,84.0 L7.8,86.6 L7.8,119.6 L7.9,121.4 L8.1,123.2 L8.5,125.0 L9.0,126.7 L9.7,128.4 L10.6,130.0 L11.5,131.5 L12.6,132.9 L13.9,134.3 L32.0,152.4 Z" fill="#fffdf8" stroke-width="1.1"/><g stroke-width="0.45" opacity="0.55"><path d="M41.5,152.4 L26.7,134.3 L25.7,132.9 L24.8,131.5 L24.0,130.0 L23.3,128.4 L22.7,126.7 L22.3,125.0 L22.0,123.2 L21.8,121.4 L21.7,119.6 L21.7,86.6 L22.0,84.0 L22.8,81.6 L24.1,79.5 L24.7,78.5 L24.9,77.3 L24.7,76.2 L24.1,75.2 L22.8,73.1 L22.0,70.6 L21.7,68.1 L21.7,29.0 L21.9,25.8 L22.5,22.6 L23.5,19.6 L24.9,16.8 L26.7,14.4"/><path d="M55.8,152.4 L45.9,134.3 L45.2,132.9 L44.6,131.5 L44.1,130.0 L43.6,128.4 L43.2,126.7 L42.9,125.0 L42.7,123.2 L42.6,121.4 L42.5,119.6 L42.5,86.6 L42.7,84.0 L43.3,81.6 L44.2,79.5 L44.6,78.5 L44.7,77.3 L44.6,76.2 L44.2,75.2 L43.3,73.1 L42.7,70.6 L42.5,68.1 L42.5,29.0 L42.7,25.8 L43.1,22.6 L43.8,19.6 L44.7,16.8 L45.9,14.4"/><path d="M70.7,152.4 L65.8,134.3 L65.5,132.9 L65.2,131.5 L64.9,130.0 L64.7,128.4 L64.5,126.7 L64.3,125.0 L64.2,123.2 L64.2,121.4 L64.2,119.6 L64.2,86.6 L64.2,84.0 L64.5,81.6 L65.0,79.5 L65.1,78.5 L65.2,77.3 L65.1,76.2 L65.0,75.2 L64.5,73.1 L64.2,70.6 L64.2,68.1 L64.2,29.0 L64.2,25.8 L64.4,22.6 L64.8,19.6 L65.2,16.8 L65.8,14.4"/><path d="M85.0,152.4 L85.0,134.3 L85.0,132.9 L85.0,131.5 L85.0,130.0 L85.0,128.4 L85.0,126.7 L85.0,125.0 L85.0,123.2 L85.0,121.4 L85.0,119.6 L85.0,86.6 L85.0,84.0 L85.0,81.6 L85.0,79.5 L85.0,78.5 L85.0,77.3 L85.0,76.2 L85.0,75.2 L85.0,73.1 L85.0,70.6 L85.0,68.1 L85.0,29.0 L85.0,25.8 L85.0,22.6 L85.0,19.6 L85.0,16.8 L85.0,14.4"/><path d="M99.3,152.4 L104.2,134.3 L104.5,132.9 L104.8,131.5 L105.1,130.0 L105.3,128.4 L105.5,126.7 L105.7,125.0 L105.8,123.2 L105.8,121.4 L105.8,119.6 L105.8,86.6 L105.8,84.0 L105.5,81.6 L105.0,79.5 L104.9,78.5 L104.8,77.3 L104.9,76.2 L105.0,75.2 L105.5,73.1 L105.8,70.6 L105.8,68.1 L105.8,29.0 L105.8,25.8 L105.6,22.6 L105.2,19.6 L104.8,16.8 L104.2,14.4"/><path d="M114.2,152.4 L124.1,134.3 L124.8,132.9 L125.4,131.5 L125.9,130.0 L126.4,128.4 L126.8,126.7 L127.1,125.0 L127.3,123.2 L127.4,121.4 L127.5,119.6 L127.5,86.6 L127.3,84.0 L126.7,81.6 L125.8,79.5 L125.4,78.5 L125.3,77.3 L125.4,76.2 L125.8,75.2 L126.7,73.1 L127.3,70.6 L127.5,68.1 L127.5,29.0 L127.3,25.8 L126.9,22.6 L126.2,19.6 L125.3,16.8 L124.1,14.4"/><path d="M128.5,152.4 L143.3,134.3 L144.3,132.9 L145.2,131.5 L146.0,130.0 L146.7,128.4 L147.3,126.7 L147.7,125.0 L148.0,123.2 L148.2,121.4 L148.3,119.6 L148.3,86.6 L148.0,84.0 L147.2,81.6 L145.9,79.5 L145.3,78.5 L145.1,77.3 L145.3,76.2 L145.9,75.2 L147.2,73.1 L148.0,70.6 L148.3,68.1 L148.3,29.0 L148.1,25.8 L147.5,22.6 L146.5,19.6 L145.1,16.8 L143.3,14.4"/></g><path d="M28.5,14.4 L28.5,8.0 L141.5,8.0 L141.5,14.4" stroke-width="1.1"/><path d="M28.5,149.1 L28.5,203 L141.5,203 L141.5,149.1" stroke-width="1.1"/><g stroke-width="0.45" opacity="0.55"><path d="M34.1,149.1 L34.1,203"/><path d="M45.5,149.1 L45.5,203"/><path d="M56.8,149.1 L56.8,203"/><path d="M68.0,149.1 L68.0,203"/><path d="M79.3,149.1 L79.3,203"/><path d="M90.7,149.1 L90.7,203"/><path d="M102.0,149.1 L102.0,203"/><path d="M113.2,149.1 L113.2,203"/><path d="M124.5,149.1 L124.5,203"/><path d="M135.8,149.1 L135.8,203"/></g></svg>';
document.addEventListener('DOMContentLoaded',function(){
 var w=document.querySelector('.wrap');if(!w)return;
 var p=location.pathname;
 function el(t,c,h){var e=document.createElement(t);if(c)e.className=c;if(h)e.innerHTML=h;return e;}
 var brand=el('div','sb-brand','<div class="t">Smart<b>Blink</b></div><div class="by">by Amdy</div>');
 function wm(){document.body.appendChild(el('div','sb-wm',SB_LAMP));}
 document.querySelectorAll('form[action="/exit"] button, form[action*="refresh"] button, form[action="/"] button').forEach(function(b){b.className+=' g';});
 if(p=='/'||p==''){
  w.insertBefore(brand,w.firstChild);
  brand.insertAdjacentElement('afterend',el('div','sb-hero',SB_LAMP));
  var card=el('div','sb-card');
  w.querySelectorAll('form').forEach(function(f){card.appendChild(f);});
  w.appendChild(card);
  var a=card.querySelector('form[action="/wifi"] button');if(a)a.textContent='Connect to Wi-Fi';
  var x=card.querySelector('form[action="/exit"] button');if(x)x.textContent='Exit setup';
  card.appendChild(el('p','sb-hint','Connect your lamp to your home Wi-Fi.<br>Home Assistant (MQTT) is optional &ndash; the lamp also works on its own.'));
 } else if(p.indexOf('wifisave')>=0){
  w.insertBefore(brand,w.firstChild);
  var m=w.querySelector('.msg');
  if(m)m.innerHTML='<div class="sb-ok"><svg width="26" height="26" viewBox="0 0 24 24" fill="none" stroke="#24211d" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"><path d="M5 12.5l4.5 4.5L19 7.5"/></svg></div><div class="sb-h2">All set</div>Your lamp is connecting to your Wi-Fi.<br>You can close this page and reconnect your phone to your home network.';
  wm();
 } else if(p.indexOf('wifi')>=0){
  w.insertBefore(el('div','sb-h2','Choose your network'),w.firstChild);
  var items=[].slice.call(w.querySelectorAll('a[data-ssid]')).map(function(a){return a.parentNode;});
  if(items.length){var c=el('div','sb-card');items[0].parentNode.insertBefore(c,items[0]);items.forEach(function(i){c.appendChild(i);});}
  var s=document.querySelector('label[for=s]');if(s)s.textContent='Network';
  var sp=document.querySelector('label[for=showpass]');if(sp)sp.textContent='Show password';
  var sv=document.querySelector('button[type=submit]');if(sv)sv.textContent='Save';
  wm();
 } else {
  w.insertBefore(brand,w.firstChild);
  var m2=w.querySelector('.msg');if(m2)m2.innerHTML='Setup closed. Your lamp keeps working.';
  else if(p.indexOf('exit')>=0)w.appendChild(el('div','msg','Setup closed. Your lamp keeps working.'));
  wm();
 }
});
</script>)SBPORTAL";

static const char PORTAL_FOOTER[] = R"SBPORTAL(<div class='sbft'>powered by <b>RootMaker</b> &middot; <b>RyzoBee</b></div>)SBPORTAL";
