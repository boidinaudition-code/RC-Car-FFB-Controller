const cv = document.createElement('canvas'), ctx=cv.getContext('2d',{alpha:false,willReadFrequently:true});
cv.width=320; cv.height=240;
const bg='#080e14', white='#f3f8ff', muted='#adc2d1',dim='#8296a8', ice='#4de8ef',blue='#163140',lime='#61f49a',orange='#ffb437',danger='#ff6c70',red='#ff585d', track='#273949', border='#2c3d49',slate='#131f2a';
const fore='#08171c', B='Barlow Condensed', I='Inter';
const TWO=Math.PI*2;
let name,issues=[],fontSamples={};
function box(x,y,w,h,c,r=0){ctx.fillStyle=c;if(!r){ctx.fillRect(x,y,w,h);return}ctx.beginPath();ctx.roundRect(x,y,w,h,r);ctx.fill();}
function stroke(points,col=white,weight=2,fill=false){ctx.beginPath();ctx.strokeStyle=col;ctx.lineWidth=weight;ctx.lineJoin='round';ctx.lineCap='round';points.forEach(([x,y],i)=>i?ctx.lineTo(x,y):ctx.moveTo(x,y));if(fill){ctx.fillStyle=col;ctx.fill()}else ctx.stroke()}
function circ(x,y,r,c,w=2,filled=false,a=0,b=TWO){ctx.beginPath();ctx.strokeStyle=ctx.fillStyle=c;ctx.arc(x,y,r,a,b);ctx.lineWidth=w;ctx.lineCap='round';if(filled)ctx.fill();else ctx.stroke()}
function font(size,face=I,weight=700,space=0){ctx.font=weight+' '+size+'px "'+face+'"';ctx.letterSpacing=space+'px';ctx.textBaseline='alphabetic';ctx.textAlign='left';}
function text(t,x,y,size,c=white,align='left',maxW=320,face=I,wt=700,space=0,minSize=10){
 t=String(t);font(size,face,wt,space);let tm=ctx.measureText(t);
 while(tm.width>maxW+.1&&size>minSize){size--;font(size,face,wt,space);tm=ctx.measureText(t)}
 let tw=tm.width;let tx=Math.round(x-(align==='center'?tw/2:align==='right'?tw:0));
 if(tx<-.5||tx+tw>320.5||tw>maxW+.5||y-tm.actualBoundingBoxAscent<0||y+tm.actualBoundingBoxDescent>240)issues.push([name,t,tx,y,tw,maxW]);
 ctx.fillStyle=c;ctx.fillText(t,tx,y);
 fontSamples[face+size]=(fontSamples[face+size]||0)+1;
}
function big(t,x,y,size,c=white,w=294,align='center'){text(t,x,y,size,c,align,w,B)}
function cap(t,x,y,c=muted,w=300,size=11,align='center'){text(t,x,y,size,c,align,w,I,700,.8)}
function power(x,y,r,c){circ(x,y+1,r,c,2.4,false,-.93,Math.PI+.93);stroke([[x,y-r-1],[x,y+1]],c,2.5)}
function wheel(x,y,r,c){
 circ(x,y,r,c,r*.19);circ(x,y,r*.25,c,2,true);
 stroke([[x-r*.88,y-r*.19],[x,y],[x+r*.88,y-r*.19]],c,r*.19);
 stroke([[x,y],[x,y+r*.88]],c,r*.19);
}
function tick(x,y,r,c){stroke([[x-r*.7,y],[x-r*.16,y+r*.51],[x+r*.76,y-r*.57]],c,Math.max(2,r*.23))}
function arrow(x,y,r,c,up=true){ctx.save();ctx.translate(x,y);if(!up)ctx.rotate(Math.PI);
 stroke([[-.9*r,-.04*r],[0,-r],[.9*r,-.04*r],[.32*r,-.04*r],[.32*r,r],[-.32*r,r],[-.32*r,-.04*r]],c,1,true);ctx.restore()}
function caution(x,y,r,c){stroke([[x-r,y+r*.75],[x,y-r*.93],[x+r,y+r*.75],[x-r,y+r*.75]],c,Math.max(2,r*.14));stroke([[x,y-r*.3],[x,y+r*.1]],c,r*.16);circ(x,y+r*.42,r*.085,c,2,true)}
function keySize(t){font(11);return Math.max(19,Math.ceil(ctx.measureText(t).width+11))}
function key(x,y,k,c=muted){let w=keySize(k);box(x,y,w,18,c,4);box(x+1,y+1,w-2,16,slate,3);
 if(k=='△')stroke([[x+5,y+13],[x+w/2,y+5],[x+w-5,y+13],[x+5,y+13]],c,1.4);
 else if(k==='□')box(x+5,y+5,w-10,8,c,1),box(x+6,y+6,w-12,6,slate,0);
 else if(k==='○')circ(x+w/2,y+9,4,c,1.4);
 else text(k,x+w/2,y+13,11,c,'center',w-4);
 return w
}
function menuKey(x,y,w,h,c) {
 const wide=h>26, edge=wide?2:1, r=wide?7:4;
 box(x,y,w,h,c,r);box(x+edge,y+edge,w-2*edge,h-2*edge,slate,r-edge);
 const pad=Math.round(w*.22), thick=wide?3:2, space=wide?7:5;
 for(let j=-1;j<=1;j++)box(x+pad,Math.round(y+(h-thick)/2)+j*space,w-2*pad,thick,c,1)
}
function footer(items){
 box(0,210,320,30,slate);box(0,210,320,1,border);
 if(typeof items=='string'){text(items,160,230,13,white,'center',298);return}
 let parts=items.map(([k,t])=>{font(12);return keySize(k)+5+Math.ceil(ctx.measureText(t).width)});
 const total=parts.reduce((a,b)=>a+b,0), gap=items.length>1?(296-total)/(items.length-1):0;
 if(items.length>1&&gap<6)issues.push([name,'footer',gap]);
 let x=items.length===1?(320-total)/2:12;
 items.forEach(([k,t],i)=>{let x0=Math.round(x);let w=key(x0,216,k,muted);text(t,x0+w+5,230,12,white);x+=parts[i]+gap});
}
function header(left='ARMÉ',right='ON'){
 const ok=left==='ARMÉ', err=left==='ARRÊT'||left==='DÉFAUT',busy=left==='ARMEMENT';
 const l=err?danger:ok?lime:busy?ice:white;
 const r=right==='ON'?ice:right==='PRÊT'?lime:right==='ERREUR'?danger:muted;
 box(0,0,320,52,bg);box(0,0,159,51,err?'#3e141b':ok?'#092a21':'#17232f');
 box(161,0,159,51,right==='ON'?'#08252f':right==='PRÊT'?'#092a21':'#141d27');
 const draw=(s,x,size,f,c)=>{font(size,B);while(ctx.measureText(s).width>110)font(--size,B);
 const start=Math.round(x-(ctx.measureText(s).width+35)/2);f(start+11,25,10.5,c);
 big(s,start+34,Math.round(26+size*.35),size,c,115,'left')};
 draw(left,80,35,power,l);draw('FFB '+right,240,34,wheel,r);
 box(0,50,159,2,ok?lime:err?danger:border);box(161,50,159,2,right==='ON'?ice:right==='PRÊT'?lime:border);
}
function triplet(gear='AV',profile=3,gain=30,lit=''){
 let col=gear==='AR'?orange:gear==='AV'?ice:dim;
 box(0,52,320,64,'#111c26');
 if(lit==='gain'||lit==='profile'){let x=lit==='gain'?213:108;box(x,52,lit==='gain'?107:104,64,'#0c343a');box(x,113,lit==='gain'?107:104,3,ice)}
 box(107,62,1,44,border);box(212,62,1,44,border);
 cap('SENS',54,69,muted);cap('PROFIL',160,69,muted);cap('GAIN FFB',266,69,muted);
 if(gear!=='—')arrow(32,92,10,col,gear==='AV');
 big(gear,gear==='—'?54:66,105,36,col);
 big('P'+profile,160,105,36,lit==='profile'?ice:white);
 big(gain+' %',266,105,36,lit==='gain'?ice:white);
}
function gauge(y,label,p,col,bi=false){
 text(label,12,y+5,13,white,'left',74);
 const x=89; let n=20;
 for(let j=0;j<n;j++){
 let a=bi?(p>0?10-j-1:j-10):j;
 let fill=p==null?0:Math.min(1,Math.max(0,Math.abs(p)/(bi?10:5)-a)); if(a<0)fill=0;
 let dx=x+j*8;
 box(dx,y-5,6,11,track,1);
 let w=Math.round(fill*6);if(w>0)box(dx+((bi&&p>0)?6-w:0),y-5,w,11,col,1);
 }
 if(bi)box(x+78,y-8,2,17,white);
 let value=p==null?'—':(bi&&p!==0?(p>0?'← ':'→ '):'')+Math.abs(p)+' %';
 text(value,309,y+5,15,p==null||p===0?muted:col,'right',57,I)
}
function drive(o={}){
 const {gear='AV',gain=30,profile=3,ffb='ON',gas=0,brake=0,cmd=0,lit=''}=o;
 header('ARMÉ',ffb);triplet(gear,profile,gain,lit);
 gauge(134,'Gaz',gas,lime);gauge(164,'Frein',brake,danger);gauge(193,'Cons. FFB',ffb==='ON'?cmd:null,ice,true);
 footer([['L3','Profil'],['+ −','Gain'],['PS','Désarmer']]);
}
function popup(gear){
 drive({gear});
 let av=gear==='AV',c=av?ice:orange;
 box(0,52,320,158,bg);
 box(10,64,300,134,c,9);
 arrow(48,131,23,fore,av);big('Marche '+gear,186,150,55,fore,218);
}
function notice(main,verb,sub,config={},color=orange){
 drive(config);
 box(0,116,320,94,bg);
 box(10,121,300,83,'#30261a',7);
 caution(29,139,9,color);
 text(main,47,145,16,color,'left',255);
 text(verb,24,172,18,white,'left',274);
 text(sub,24,192,13,'#e1d2b7','left',274);
}
function applyprofile(profile,gain){
 drive({profile,gain,lit:'profile'});
 box(0,52,320,158,bg);box(10,65,300,131,ice,8);
 box(12,67,296,127,'#0a292f',7);
 cap('PROFIL ACTIF',160,91,ice,240,13);
 big('P'+profile,84,159,66,white);box(143,106,1,61,'#34707a');
 cap('GAIN FFB',220,118,muted);big(gain+' %',220,161,45,ice);
}
function menu(title,rows,sel,edit=false,diag=false,prof=3){
 box(0,0,320,43,slate);box(0,42,320,1,border);
 if(diag){
  stroke([[12,23],[17,23],[21,12],[26,31],[30,22],[36,22]],ice,2.3);
 } else {
  for(let i=0;i<3;i++){let y=14+i*8;box(12,y,24,2,ice,1);circ([19,30,22][i],y+1,3.8,ice,1,true)}
 }
 big(title,46,31,28,white,184,'left');
 if(!diag){box(260,7,48,29,'#16404a',5);big('P'+prof,284,29,23,ice)}
 else cap('DÉSARMÉ',273,27,muted,80,12);
 rows.forEach(([label,v],i)=>{
  let chosen=i===sel,y=43+i*28;
  if(chosen){
    box(0,y,320,28,edit?'#09434b':'#15343f');
    box(0,y,4,28,ice)
  }else if(i>0&&i!==sel+1)box(12,y,296,1,'#1c2b36');
  text(label,13,y+19,14,chosen?ice:diag?muted:white,'left',183,I,chosen?700:diag?400:700);
  if(diag){text(v,307,y+19,15,white,'right',134);return}
  if(chosen&&edit){box(211,y+2,97,24,ice,4);text('‹',223,y+19,18,fore,'center');text(v+' %',260,y+18,15,fore,'center');text('›',297,y+19,18,fore,'center')}
  else {
    box(168,y+12,72,5,'#30424f',1);
    if(v)box(168,y+12,Math.max(2,Math.round(72*v/100)),5,chosen?ice:'#80a9b5',1);
    text(v+' %',307,y+19,15,chosen?ice:white,'right');
  }
 });
 footer(diag?[['△','Retour à la conduite']]:edit?[['×','Valider'],['○','Annuler'],['↕','5 pts']]:[['↕','Choisir'],['×','Modifier'],['△','Retour']]);
}
const rows=[['Gain global',30],['Recentrage',20],['Amortissement',5],['Latéral + roulis',20],['Lacet',20],['Bosses',10]];
function startup(heading,main,verb,style='wheel',c=ice,second='OFF'){
 header('DÉSARMÉ',second);
 cap(heading,160,75,c,296,12);
 if(style==='wheel'){
  wheel(160,111,20,c);
  if(heading.startsWith('CENTRAGE')){
   circ(160,111,28,c,2,false,-.47,.47);
   circ(160,111,28,c,2,false,Math.PI-.47,Math.PI+.47);
   stroke([[181,124],[185,125],[189,121]],c,2);
   stroke([[139,98],[135,97],[131,101]],c,2)
  }
 }else if(style==='sensor'){
  let x=160;
  stroke([[128,113],[139,113],[147,96],[156,126],[164,103],[171,113],[192,113]],c,3);
  box(132,131,56,2,track)
 }else if(style==='link'){
  circ(160,119,4,c,2,true);
  for(let r of [12,22,32])circ(160,119,r,c,3,false,-2.36,-.782);
 }else if(style==='lock'){
  circ(160,109,20,c,2);tick(160,109,13,c)
 }else if(style==='warning'){caution(160,111,22,c)}
 else if(style==='wait'){for(let i=-1;i<=1;i++)circ(160+i*20,112,5,i===-1?ice:i?'#397682':'#69b1c1',2,true)}
 big(main,160,166,30,white,300);text(verb,160,191,14,muted,'center',300);
 if(heading.startsWith('CENTRAGE AUTO')||heading==='DÉMARRAGE'||heading==='CONNEXION'){
   for(let i=0;i<3;i++)circ(160+13*(i-1),218,3,i===0?c:track,1,true);
 }else footer([['△','1 s   Diagnostic']]);
}
function ready(armed){
 header('DÉSARMÉ',armed?'PRÊT':'OFF');
 cap('PROFIL P3     •     GAIN 30 %',160,78,muted,300,12);
 big(armed?'Prêt à armer':'Prêt au départ',160,118,35,white);
 if(armed){
  box(17,136,286,40,'#0e333d',6);menuKey(40,143,36,26,ice);text('Maintiens 1 s pour armer',91,161,14,white,'left',192);
  text('Le FFB s’active après l’armement.',160,196,13,muted,'center',298)
 }else{
  key(42,134,'R3',ice);text('Maintiens 1 s pour le FFB',86,148,14,white,'left',220);
  menuKey(39,166,32,24,muted);text('1 s pour armer sans FFB',86,183,14,muted,'left',220)
 }
 footer([['L3','Profil'],['↔','Réglages'],['△','1 s Diag.']]);
}
function hold(k,pct){
 const r=k==='R3',full=pct===100,c=full?lime:ice;
 header('DÉSARMÉ',r?'OFF':'PRÊT');
 cap(r?'RETOUR DE FORCE':'ARMEMENT DU RUSTLER',160,77,muted,290,12);
 if(r)big((full?'Relâche ':'Maintiens ')+k,160,123,36,c,294);
 else {
  const label=full?'Relâche':'Maintiens';
  font(36,B);
  const w=Math.ceil(ctx.measureText(label).width),left=Math.round((320-w-12-44)/2);
  big(label,left,123,36,c,205,'left');menuKey(left+w+12,92,44,36,c)
 }
 box(17,142,286,17,track,4);box(17,142,Math.round(286*pct/100),17,c,4);
 big(pct+' %',160,192,29,c);
 footer('Volant centré et pédales relâchées');
}
function alertScreen(headline,what,next,mode,foot,c=danger){
 const local=mode==='drive';
 header(local?'ARMÉ':(mode==='USB'||mode==='loss')?'DÉFAUT':'ARRÊT','OFF');
 box(9,62,302,139,c,8);box(11,64,298,135,c===orange?'#2a2015':'#301419',6);
 caution(34,93,13,c);
 big(headline,57,104,30,c,241,'left');
 box(26,118,267,1,c===orange?'#604525':'#6a3039');
 text(what,160,148,16,white,'center',272);
 text(next,160,175,14,white,'center',273);
 footer(foot)
}
function changeGain(val,plus=true){
 drive({gain:val,lit:'gain',gas:42,cmd:plus?14:19});
 box(0,210,320,30,'#0d353b');
 text('P3',17,230,14,ice);
 text(plus?'Gain augmenté':'Gain réduit',154,230,14,white,'center');
 text(plus?'+5 pts':'−5 pts',304,230,14,ice,'right');
}
function pending(){
 drive();
 box(0,116,320,94,bg);box(10,122,300,81,slate,6);
 for(let i=0;i<3;i++)circ(26+i*7,147,2.4,i===0?ice:i===1?'#69b1c1':'#397682',1,true);
 text('Demande de marche AR',53,153,16,white);
 text('Attente de la voiture…',26,184,15,muted);
}
