const fs=require('node:fs'),path=require('node:path');
const charts=JSON.parse(fs.readFileSync(path.join(__dirname,'existing-charts.json'),'utf8'));
const C={bg:'#111315',panel:'#181B1F',raised:'#20252B',line:'#323B45',text:'#E1E7EE',sub:'#A8B6C5',muted:'#8292A3',accent:'#79C9C1',red:'#EA8B92',gold:'#D9B774',green:'#78C4A9',blue:'#83AAD8'};
const esc=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
const rect=(x,y,w,h,fill=C.panel,stroke=C.line,r=8)=>`<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${fill}" stroke="${stroke}"/>`;
const line=(x,y,x2,y2,color=C.line,dash='')=>`<line x1="${x}" y1="${y}" x2="${x2}" y2="${y2}" stroke="${color}" ${dash?`stroke-dasharray="${dash}"`:''}/>`;
const text=(x,y,s,size=13,color=C.sub,weight=400)=>`<text x="${x}" y="${y}" font-size="${size}" fill="${color}" font-weight="${weight}">${esc(s)}</text>`;
const rows=(x,y,ss,size=13,color=C.sub,lh=21)=>ss.map((s,i)=>text(x,y+i*lh,s,size,color)).join('');
const pill=(x,y,s,color=C.sub,w)=>{w=w||[...s].reduce((a,c)=>a+(/[\u2e80-\uffff]/.test(c)?11:6.5),16);return rect(x,y,w,24,C.raised,C.line,5)+text(x+8,y+16,s,11,color);};
const button=(x,y,w,s,on=false)=>rect(x,y,w,30,on?'#253C40':C.raised,on?'#567F7D':C.line,6)+text(x+10,y+20,s,12,on?C.accent:C.sub);
const circle=(x,y,r,col,fill='none')=>`<circle cx="${x}" cy="${y}" r="${r}" stroke="${col}" fill="${fill}"/>`;
const diamond=(x,y,col)=>`<path d="M${x},${y-5}L${x+5},${y}L${x},${y+5}L${x-5},${y}Z" fill="${col}"/>`;
const svgEmbed=(obj,x,y,w,h,prefix)=>obj.svg.replace('<svg ',`<svg x="${x}" y="${y}" width="${w}" height="${h}" `).replace(/id="([^"]+)"/g,`id="${prefix}-$1"`).replace(/url\(#([^\)]+)\)/g,`url(#${prefix}-$1)`);
const panel=(x,y,w,h,name,tag='')=>rect(x,y,w,h)+text(x+16,y+28,name,15,C.text,600)+(tag?text(x+w-16-tag.length*12,y+28,tag,11,C.muted):'');
function tabs(active){let out='';let x=436; // central controls separate
 const names=['事件分布','信息总结','提示草稿'];
 names.forEach((s,i)=>{out+=`<g data-action="${i}" style="cursor:pointer">${button(424===0?0:40+i*106,528,98,s,i===active)}</g>`;});return out;}
function leftContent(mode){let o=tabs(mode);
 if(mode===0){
  o+=text(40,588,'行动 → 问题类型',13,C.text,500)+pill(238,570,'7 次失败调用',C.sub,148);
  // Only observed classification. Original three-column recovery distribution is not presented as cause.
  const ax=56,bx=308,top=632,k=20;
  const sources=[['读取 / 搜索',1,C.blue],['执行命令',5,C.accent],['修改文件',1,'#AA9CCB']];
  const targets=[['路径缺失',1],['命令语法',2],['数据结构',2],['编辑匹配',1],['原因待确认',1]];
  let sy=top;const ss=sources.map(([n,v,c])=>{let t={n,v,c,y:sy,h:v*k};sy+=v*k+22;return t;});
  let ty=top;const ts=targets.map(([n,v])=>{let t={n,v,y:ty,h:v*k};ty+=v*k+12;return t;});
  const pairs=[[0,0,1],[1,1,2],[1,2,2],[1,4,1],[2,3,1]],so={},ti={};
  pairs.forEach(([a,b,v])=>{let sy=ss[a].y+(so[a]||0),ty=ts[b].y+(ti[b]||0),h=v*k;so[a]=(so[a]||0)+h;ti[b]=(ti[b]||0)+h;
   o+=`<path d="M${ax+8},${sy} C164,${sy} 214,${ty} ${bx},${ty} L${bx},${ty+h} C214,${ty+h} 164,${sy+h} ${ax+8},${sy+h} Z" fill="${ss[a].c}" opacity=".28"/>`;});
  ss.forEach(t=>o+=rect(ax,t.y,8,t.h,t.c,'none',0)+text(40,t.y-8,t.n+' '+t.v,11,C.sub));
  ts.forEach(t=>o+=rect(bx,t.y,8,t.h,C.gold,'none',0)+text(bx-8,t.y-8,t.n+' '+t.v,11,C.sub));
  o+=line(40,904,392,904)+rows(40,932,['流宽只表示失败调用次数','这里呈现分布，不说明谁造成了评测失败','恢复未确认的事件，不连到“已恢复”'],12,C.sub,23);
  o+=button(40,1022,352,'转到信息总结，查看事实与待确认解释');
 } else if(mode===1){
  o+=pill(40,575,'当前问题：步骤 38',C.accent,154)+pill(204,575,'解释待确认',C.gold,120);
  o+=text(40,628,'01  观察到的事实',13,C.text,500);
  o+=rows(40,651,['步骤 38 的 pwsh 调用返回 ParserError，','退出码为 1。错误发生在诊断用分析命令中。'],13,C.sub,21);
  o+=pill(40,687,'步骤 38',C.accent,78)+pill(126,687,'返回 seq 283',C.sub,112);
  o+=line(40,725,392,725);
  o+=text(40,752,'02  候选解释',13,C.text,500)+pill(263,734,'模型草稿',C.gold,86);
  o+=rows(40,777,['可能将 Bash 的多行输入写法用于 PowerShell。','这是对本次调用的解释，不是验收失败原因；','需对照命令与返回原文确认。'],13,C.sub,21);
  o+=pill(40,830,'依据：命令 + 返回',C.accent,164);
  o+=line(40,871,392,871);
  o+=text(40,898,'03  与验收问题的关系',13,C.text,500);
  o+=rows(40,923,['sun_hold_rate 在步骤 32 已经未通过；','步骤 38 位于随后的诊断过程中。','目前不能把这次操作失败归为验收失败的来源。'],13,C.sub,22);
  o+=pill(40,982,'归因：尚不能判定',C.gold,158);
  o+=button(40,1031,165,'查看关联证据')+`<g data-action="2" style="cursor:pointer">${button(217,1031,175,'整理为提示草稿')}</g>`;
 }else{
  o+=text(40,595,'用于相似任务的高层检查提示',14,C.text,500)+pill(40,610,'草稿 · 待人工审核',C.gold,170);
  o+=text(40,672,'适用情境',12,C.muted)+rows(40,699,['Agent 在 Shell 中执行临时分析脚本。'],13,C.sub);
  o+=text(40,752,'建议提示',12,C.muted);
  o+=rect(40,767,352,155,C.raised,C.line,6)+rows(54,796,['运行多行分析脚本前，先确认执行环境和','Shell 语法。核对输入数据的字段、维度及','单位，再用最小样本验证；确认可执行后，','再展开完整分析。'],13,C.text,25);
  o+=text(40,953,'证据与边界',12,C.muted)+rows(40,980,['依据：L1 步骤 38 的命令与返回','这是预防性检查建议，未验证跨任务收益。'],12,C.sub,22);
  o+=button(40,1038,106,'编辑')+button(155,1038,107,'确认保存')+button(271,1038,121,'复制草稿');
 }
 return o;
}
function build(mode){let o=`<svg xmlns="http://www.w3.org/2000/svg" width="1600" height="1132" viewBox="0 0 1600 1132"><style>text{font-family:Inter,-apple-system,BlinkMacSystemFont,'PingFang SC','Microsoft YaHei',sans-serif} .mono{font-family:SFMono-Regular,Menlo,monospace}</style>`+rect(0,0,1600,1132,C.bg,'none',0);
 o+=circle(32,29,9,C.accent)+circle(32,29,6,C.accent)+text(52,35,'ORBIT',18,C.text,600)+text(123,35,'Agent 过程与证据',13,C.sub);
 ['Baseline','L1','L2','L3','L4'].forEach((n,i)=>o+=button(623+i*77,13,n==='Baseline'?72:60,n,n==='L1'));
 o+=pill(1202,16,'UI 方案 · 保留 2–1–2',C.sub,189)+button(1404,13,72,'重置')+button(1488,13,88,'图例');
 o+=line(0,59,1600,59);
 // Original five-area organization, no added sixth panel.
 o+=panel(24,76,384,404,'时间图')+button(334,88,58,'全程');
 o+=text(40,133,'时间、行为与反馈 · 底部刷选范围',12,C.muted);
 o+=svgEmbed(charts.timeline[0],32,151,368,200,'time');
 o+=svgEmbed(charts.brush[0],32,356,368,37,'brush');
 o+=text(40,414,'全程 425.7 s · 101 步',12,C.sub)+text(40,441,'后台任务 23：47.3–86.5 s · 完成通知',11,C.accent)+text(40,462,'后台任务 66：270.3–306.7 s · 首次完成结果',11,C.accent);
 o+=panel(24,492,384,616,'问题分析')+text(247,520,'原桑吉图区域',11,C.muted)+leftContent(mode);
 // Central orbit comes verbatim from current app. Original coordinates/encoding intact.
 o+=panel(420,76,760,1032,'卫星轨迹图')+button(981,89,94,'鱼眼查看',true)+button(1085,89,78,'复位');
 o+=pill(436,132,'正式 1 · FAIL 1/11',C.red,153)+pill(598,132,'正式 2 · PASS',C.accent,139)+pill(954,132,'焦点：步骤 38',C.accent,179);
 o+=text(436,180,'轨道主体与原版一致；鱼眼仅展开局部，位置编码不变',12,C.muted);
 o+=svgEmbed(charts.orbit[0],432,189,736,616.4,'orbit');
 // Mark local focus without changing base chart.
 o+=circle(1014,704,43,C.accent)+line(981,736,756,842,C.accent,'4 4');
 // In-place local fish-eye inset: preserved original geometry magnified, plus readable labels.
 o+=rect(436,819,352,238,'#171F26','#567F7D',8)+text(450,844,'鱼眼局部 · 诊断分析阶段',13,C.text,500)+text(653,844,'约 2×',11,C.accent);
 let lens=charts.orbit[0].svg.replace('viewBox="0 0 800 670"','viewBox="505 457 158 135"');
 // Suppress labels inside lens only; annotate selected steps so zoomed text does not collide.
 lens=lens.replace(/<text\b[\s\S]*?<\/text>/g,'');
 o+=svgEmbed({svg:lens},450,853,324,164,'lens');
 o+=pill(550,877,'步骤 42',C.sub,76)+pill(570,985,'步骤 40',C.red,76)+pill(679,985,'步骤 38',C.red,76);
 o+=text(450,1037,'局部查看，不表示步骤 42 已确认修复',11,C.muted);
 o+=text(810,845,'当前焦点',13,C.text,500)+pill(810,860,'步骤 38 · 命令语法',C.red,193);
 o+=rows(810,911,['属于失败后的诊断活动。','操作返回已观察到错误，','与验收失败的因果关系未确认。'],13,C.sub,24);
 o+=line(810,979,1160,979)+rows(810,1008,['点选卫星 → 右上查看证据','状态图仍取所选步骤末尾的观测'],12,C.sub,24);
 o+=text(436,1086,'○ 步骤 / 阶段    ◆ 评测    虚线：基准轨道    连线不自动代表因果',11,C.muted);
 // Upper right: graph stays a graph, summary added under evidence, not elsewhere.
 o+=panel(1192,76,384,460,'证据图')+button(1495,89,64,'＋保留');
 o+=text(1208,138,'步骤 38 · pwsh',14,C.text,500)+pill(1413,121,'操作问题',C.red,146);
 o+=rect(1208,153,352,71,'#121920',C.line,5)+`<text class="mono" x="1220" y="174" font-size="11" fill="${C.gold}">python - &lt;&lt;'PY'</text>`+text(1220,194,'返回：ParserError · 重定向缺少文件说明',11,C.sub)+text(1220,214,'exit code 1 · seq 282 → 283',11,C.muted);
 o+=svgEmbed(charts.evidence[0],1208,230,352,136,'evidence');
 o+=line(1208,376,1560,376)+text(1208,401,'自然语言整理',13,C.text,500)+pill(1441,383,'模型草稿',C.gold,119);
 o+=rows(1208,426,['这次调用使用多行输入语法，但 Shell 在','执行 Python 前已报告解析错误。','候选解释见左侧；与验收失败关系未确认。'],12,C.sub,21);
 o+=pill(1208,493,'命令原文',C.accent,92)+pill(1308,493,'返回原文',C.accent,92)+pill(1408,493,'候选恢复',C.gold,112);
 // Lower right: status graph remains at selected-time cutoff, not future PASS.
 o+=panel(1192,548,384,560,'状态图','所选时刻');
 o+=button(1208,593,96,'当前状态',true)+button(1315,593,108,'保留状态 0');
 o+=text(1208,653,'步骤 38 / 101',14,C.text,500)+pill(1435,636,'观测到失败',C.red,125);
 o+=rows(1208,678,['179.8 s · 状态取所选对象结束时刻','仅使用此时已观察到的反馈'],12,C.muted,20);
 const stateNodes=[{x:1256,val:'4 / 9',name:'阶段推进',c:C.accent},{x:1380,val:'评测 1',name:'最近评测',c:C.red},{x:1504,val:'2 待确认',name:'问题跟踪',c:C.gold}];
 o+=line(1294,767,1342,767,C.line,'4 3')+line(1418,767,1466,767,C.line,'4 3');
 stateNodes.forEach(n=>o+=circle(n.x,767,39,n.c,'#1D2B35')+text(n.x-23,771,n.val,12,n.c)+text(n.x-24,830,n.name,12,C.sub));
 o+=text(1208,862,'当前阶段：运行试验与等待',12,C.sub);
 for(let i=0;i<9;i++)o+=rect(1208+i*40,878,35,8,i===3?C.accent:i<3?'#577D8D':'#293542','none',2);
 [['已观察问题','2'],['已确认恢复','0'],['恢复待确认','2']].forEach(([label,v],i)=>o+=rect(1208+i*120,900,112,55,C.raised,'none',5)+text(1218+i*120,920,label,11,C.muted)+text(1218+i*120,945,v,19,C.text,500));
 o+=text(1208,985,'验收状态矩阵',13,C.text,500)+text(1208,1008,'trial01_baseline · 正式 · FAIL',11,C.muted);
 for(let i=0;i<11;i++)o+=rect(1208+i*32,1024,26,24,i===10?'#56313D':'#22453E','none',3)+text(1216+i*32,1040,String(i+1),10,i===10?C.red:C.accent);
 o+=text(1208,1074,'通过 10 · 失败 1 · 未观测 0',12,C.sub);
 o+=text(24,1126,'方案边界：保留原五区与轨道；总结及跨任务提示均为待审核草稿，尚不能据此确定验收失败来源',11,C.muted);
 return o+'</svg>';
}
const names=['event-distribution','ui-proposal','prompt-draft'];
for(let i=0;i<3;i++)fs.writeFileSync(path.join(__dirname,names[i]+'.svg'),build(i));
console.log('Saved three same-layout proposal states.');
