#!/usr/bin/env python3
"""Turn the browser EBM-9 page into the plugin panel (UI/index.html).

The browser page stays the single source of truth; this script adds a plugin mode that is
active only when JUCE's native bridge (window.__JUCE__.backend) is present:
  - state goes to the native engine instead of localStorage
  - Start/Stop, auditions and Fill/Drop are sent to the engine
  - playhead, trigger LEDs and host tempo come back from the engine
  - host automation updates the knobs
  - fonts are served from inside the plugin; the panel zooms to fit the window
Usage: python3 tools/make_plugin_ui.py path/to/electro-break.html UI/index.html
"""
import sys

src, dst = sys.argv[1], sys.argv[2]
s = open(src, encoding="utf-8").read()

def rep(old, new, count=1):
    global s
    n = s.count(old)
    if n != count:
        raise SystemExit(f"expected {count} match(es), found {n}: {old[:80]!r}")
    s = s.replace(old, new)

# embedded fonts first, Google Fonts as fallback when online
rep('<link rel="preconnect" href="https://fonts.googleapis.com">',
    '<style>@font-face{font-family:"Archivo";src:url("fonts/Archivo.ttf") format("truetype");font-weight:100 900;font-stretch:62% 125%;font-style:normal}'
    '@font-face{font-family:"Archivo";src:url("fonts/Archivo-Italic.ttf") format("truetype");font-weight:100 900;font-stretch:62% 125%;font-style:italic}'
    '@font-face{font-family:"VT323";src:url("fonts/VT323.ttf") format("truetype")}</style>\n<link rel="preconnect" href="https://fonts.googleapis.com">')

# plugin-mode CSS
rep('</style>\n</head>',
    '.plug,.plug body{overflow:hidden;height:100%}\n.plug body{display:flex;justify-content:center;align-items:flex-start;background:#16171a}\n'
    '.plug .wrap{width:1330px;padding:14px 25px 18px;flex:none}\n.plug .status{display:none}\n</style>\n</head>')

# bridge
rep('<script>\n{\n',
    '<script>\n{\nconst PLUG=!!(window.__JUCE__&&window.__JUCE__.backend);\n'
    'const bridge=o=>{try{window.__JUCE__.backend.emitEvent("ebm",o)}catch(e){}};\n')

# state: no localStorage in the plugin (state lives in the Ableton set)
rep("try{const j=JSON.parse(localStorage.getItem('ebm4'));", "try{const j=PLUG?null:JSON.parse(localStorage.getItem('ebm4'));")
rep("const save=()=>{try{localStorage.setItem('ebm4',JSON.stringify({S,P,B}))}catch(e){}};",
    "let sendPending=false;\nconst save=()=>{if(PLUG){if(!sendPending){sendPending=true;setTimeout(()=>{sendPending=false;bridge({type:'state',S,P,B})},30)}return}"
    "try{localStorage.setItem('ebm4',JSON.stringify({S,P,B}))}catch(e){}};")

# no Web Audio engine in the plugin
rep("function ensure(){if(!ac){", "function ensure(){if(PLUG)return;if(!ac){")
rep("function start(){ensure();", "function start(){if(PLUG){bridge({type:'play'});lcd('START',plugHost?'HOST IS PLAYING':'INTERNAL CLOCK',900);return}ensure();")
rep("function stop(){clearInterval(timer);", "function stop(){if(PLUG){bridge({type:'stop'});return}clearInterval(timer);")
rep("timer?stop():start()", "(PLUG?plugPlay:timer)?stop():start()", count=2)
rep("if(hear){ensure();VX[V[i].id](eng,eng.vo[i],ac.currentTime+.005,1,P[i])}",
    "if(hear){if(PLUG)bridge({type:'audition',i});else{ensure();VX[V[i].id](eng,eng.vo[i],ac.currentTime+.005,1,P[i])}}")
rep("const on=v=>{perf[k]=v;", "const on=v=>{perf[k]=v;if(PLUG)bridge({type:'perf',fill:perf.fill,drop:perf.drop});")
rep("let plugPlay", "let plugPlay", count=0)  # sanity: not present yet
# inside a DAW the Space bar belongs to the host transport
rep("if(e.code==='Space'){e.preventDefault();", "if(e.code==='Space'){if(PLUG)return;e.preventDefault();")
rep('<span class="cap">Space start · 1–4 pattern · F fill · D drop</span>', '<span class="cap" id="keyLegend">Space start · 1–4 pattern · F fill · D drop</span>')

# playhead / tempo / automation from the engine, then handshake
rep("\npaintAll();\n}\n</script>", r"""
let plugPlay=false,plugHost=false,plugLast=-1,plugHostBpm=null;
if(PLUG){
  document.documentElement.classList.add('plug');
  {const kw=$('exp').closest('.kw');if(kw)kw.style.display='none'}
  $('keyLegend').textContent='Follows Live tempo and transport · MIDI notes trigger drums · 1–4 pattern · F fill · D drop';
  const wrap=document.querySelector('.wrap');
  const fit=()=>{wrap.style.zoom=1;const r=wrap.getBoundingClientRect();const z=Math.max(.3,Math.min(innerWidth/r.width,innerHeight/r.height));wrap.style.zoom=z.toFixed(4)};
  addEventListener('resize',fit);setTimeout(fit,30);setTimeout(fit,400);if(document.fonts&&document.fonts.ready)document.fonts.ready.then(fit);
  const be=window.__JUCE__.backend;
  be.addEventListener('load',m=>{
    const st=m&&m.state;
    if(st&&st.S){S={...S,...st.S,filter:0};if(Array.isArray(st.P)&&st.P.length===V.length)P=st.P.map((p,i)=>({...P[i],...p}));if(Array.isArray(st.B)&&st.B.length===4)B=st.B}
    paintAll();save();
  });
  be.addEventListener('auto',a=>{
    if(a&&a.S)Object.assign(S,a.S);if(a&&Array.isArray(a.P))a.P.forEach((p,i)=>{if(p&&P[i])Object.assign(P[i],p)});
    allKnobs.forEach(k=>k.draw());paintEcho();paintMod();paintRev();
    if(a&&a.S&&'sw' in a.S)seg7($('swD'),String(S.sw));if(a&&a.S&&'filter' in a.S){rk.style.left=(50+S.filter*46)+'%'}
  });
  be.addEventListener('pos',p=>{
    plugPlay=!!p.play;plugHost=!!p.host;const run=!!p.run;
    if(!run){if(plugLast!==-1){plugLast=-1;setNow(-1);liveBank=-1;paintBanks();$('runL').className='led'}}
    else if(p.s>=0&&p.s!==plugLast){
      plugLast=p.s;const now=performance.now();setNow(p.s);
      V.forEach((v,i)=>{if(B[p.b]&&B[p.b][i][p.s]&&playable(i))trigT[i]=now});
      $('runL').className='led'+(p.s%4===0?' on':'');blink=p.s%4<2;
      if(p.b!==liveBank){liveBank=p.b;if(S.chain&&p.b!==S.pat){S.pat=p.b;paintSteps();paintMap()}}paintBanks();
    }
    if(p.host){const hb=Math.round(p.bpm);if(hb!==plugHostBpm){plugHostBpm=hb;seg7($('bpmD'),String(hb).padStart(3,' '))}}
    else if(plugHostBpm!==null){plugHostBpm=null;seg7($('bpmD'),String(S.bpm).padStart(3,' '))}
    playBtn.setAttribute('aria-pressed',String(run));
  });
}
paintAll();
if(PLUG)bridge({type:'ready'});
}
</script>""")

open(dst, "w", encoding="utf-8").write(s)
print(f"wrote {dst} ({len(s)//1024} KB)")
