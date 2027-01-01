function assets(){
 const sprites={};
 function save(group,x=0,y=0,w=320,h=240){
  const px=ctx.getImageData(x,y,w,h).data;
  const bytes=new Uint8Array(px.length/2);
  for(let i=0;i<px.length;i+=4){
    const c=((px[i]&248)<<8)|((px[i+1]&252)<<3)|(px[i+2]>>3);
    bytes[i/2]=c&255;bytes[i/2+1]=c>>8;
  }
  let s='';
  for(let j=0;j<bytes.length;j+=8192)s+=String.fromCharCode(...bytes.slice(j,j+8192));
  (sprites[group]??=[]).push([x,y,w,h,btoa(s)]);
 }
 function blank(c=bg){box(0,0,320,240,c)}
 function saveBody(group){save(group,0,52,320,158)}
 function bottom(group){save(group,0,210,320,30)}
 for (const [i,label] of ['DÉSARMÉ','ARMÉ','ARMEMENT','ARRÊT','DÉFAUT'].entries()){
  header(label);save('power',0,0,161,52)
 }
 for(const s of ['OFF','PRÊT','ON']){header('ARMÉ',s);save('force',161,0,159,52)}
 for(const s of ['—','AV','AR']){triplet(s);save('direction',0,52,108,64)}
 for(let p=1;p<=3;p++){
   triplet('AV',p);save('profile',108,52,105,64);
   applyprofile(p,0);save('profActive',0,52,152,158);
   blank();menu('Réglages FFB',rows,0,false,false,p);save('setHead',0,0,320,43)
   box(0,210,320,30,'#092a21');tick(43,225,10,lime);text('Réglages P'+p+' enregistrés',174,230,14,lime,'center',255);bottom('saved');
   for(let v=0;v<=100;v+=5){
     blank();cap('PROFIL P'+p+'     •     GAIN '+v+' %',160,78,muted,300,12);save('readyInfo',0,60,320,28)
   }
 }
 for(let v=0;v<=100;v+=5){
   triplet('AV',1,v);save('gain',213,52,107,64);
   triplet('AV',1,v,'gain');save('gainLit',213,52,107,64);
   applyprofile(1,v);save('profGain',152,52,168,158);
   const fields=rows.map(([t])=>[t,v]);
   blank();menu('Réglages FFB',fields,2);save('val',163,43,157,28);save('valSel',163,99,157,28);
   blank();menu('Réglages FFB',fields,2,true);save('valEdit',163,99,157,28);
 }
 for(let p=1;p<=3;p++)for(const increase of [true,false]){
   changeGain(30,increase);box(0,210,60,30,'#0d353b');text('P'+p,17,230,14,ice);bottom('gainMsg')
 }
 for(let i=0;i<6;i++)for(let mode=0;mode<3;mode++){
   blank();menu('Réglages FFB',rows,mode?i:5-i,mode===2);
   if(mode===0)box(0,43+28*i,320,1,bg);
   save('settingRow',0,43+28*i,163,28)
 }
 blank();menu('Réglages FFB',rows,0);bottom('setFooter');
 blank();menu('Réglages FFB',rows,0,true);bottom('setEditFooter');
 blank();menu('Diagnostic',[['Roulis',''],['Lacet',''],['PWM direction',''],['PWM variateur',''],['Âge télémétrie',''],['Dernière coupure','']],-1,false,true);save('diagnostic')
 for(const reason of ['—','Bouton PS','Désarmement','Bouton Carré','STOP','USB du G29','Liaison perdue','IMU','Retour de force','Défaut']){
   blank();text(reason,307,202,15,white,'right',134);save('cut',166,185,151,23)
 }
 for(const [kind,color,size] of [['diagChar',white,15],['angleChar',muted,14]])for(const digit of '0123456789−,°/s µm—'){
   blank();font(size,I);
   const w=Math.round(ctx.measureText(digit).width);
   text(digit,0,16,size,color);save(kind,0,0,w,21);
 }
 blank();text('Écart du volant',8,16,14,muted);font(14,I);save('centerLabel',8,0,Math.ceil(ctx.measureText('Écart du volant').width),21);
 for(let i=0;i<=100;i++){
   for(const [j,color] of [lime,danger,ice,ice].entries()){
    blank();gauge(134,'',j===3?-i:i,color,j>1);save(['gas','brake','pos','neg'][j],249,123,71,22);
   }
   blank();hold('R3',i);
   save('progress',17,142,286,17);save('percent',94,164,132,34);
 }
 for(const [j,color] of [lime,danger,ice,ice].entries()){
   for(let k=0;k<=6;k++){
     blank();box(89,129,6,11,track,1);
     if(k)box(89+(j===2?6-k:0),129,k,11,color,1);
     save('bar',89,129,6,11)
   }
 }
 blank();gauge(134,'',null,ice,true);save('unknown',249,123,71,22);
 blank();drive();save('gaugeLegend',0,116,89,94);bottom('driveFooter');
 blank();ready(true);bottom('readyFooter');save('readyFfb',0,89,320,121);
 blank();ready(false);save('readyStart',0,89,320,121);
 for(const d of ['AV','AR']){
    popup(d);saveBody('confirmed');
    for(const [reason,action] of [
       ['Relâche les deux pédales.','Puis réappuie sur la palette '+(d==='AR'?'gauche':'droite')+'.'],
       ['Reste au neutre 0,5 s.','Puis réappuie sur la palette '+(d==='AR'?'gauche':'droite')+'.'],
       ['Relâche les deux palettes.','Puis réessaie au neutre.']
    ]){
      notice('Marche '+d+' refusée',reason,action);save('gearRefused',0,116,320,94)
    }
    pending();box(51,129,256,36,slate);text('Demande de marche '+d,53,153,16,white);save('pending',0,116,320,94)
 }
 notice('Changement refusé','Relâche les deux palettes.','Puis réessaie au neutre.');save('both',0,116,320,94);
 notice('Marche AR indisponible','Le mode Race est actif.','Seule la marche AV est disponible.');save('race',0,116,320,94);
 notice('Profil inchangé','Relâche les deux pédales.','Puis appuie à nouveau sur L3.');save('profRefused',0,116,320,94);
 for(const k of ['R3','☰'])for(const i of [60,100]){
   blank();hold(k,i);save('gesture',0,52,320,87);bottom('gestureFooter')
 }
 blank();cap('DIAGNOSTIC',160,77,muted,290,12);big('Maintiens Triangle',160,123,36,ice,294);save('diagHold',0,52,320,87);footer('Ouverture après 1 seconde');bottom('diagFooter');
 const actions={
  wheel:()=>startup('DÉMARRAGE','Branche le G29','Laisse la jante dégagée.'),
  centering:()=>startup('CENTRAGE AUTOMATIQUE','Le volant se recentre','Garde les mains à l’écart.'),
  centered:()=>startup('CENTRAGE INTERROMPU','Vérifie le centre','','warning',orange),
  car:()=>startup('CONNEXION','Allume le Rustler','En attente de la voiture…','link'),
  imu:()=>startup('CALIBRATION IMU','Garde la voiture immobile','Pose le châssis à plat.','sensor'),
  neutral:()=>startup('AVANT DE CONTINUER','Centre le volant','Relâche les deux pédales.','wheel',orange),
  arming:()=>{startup('DEMANDE ENVOYÉE','Armement en cours','Garde les pédales relâchées.','wait',ice,'PRÊT');footer('En attente de la voiture…')},
  stop:()=>alertScreen('Arrêt d’urgence','Vérifie le bouton STOP.','Réinitialise ensuite le D1.','stop','Réarmement manuel requis'),
  lost:()=>alertScreen('Liaison perdue','Vérifie la voiture.','Attends le retour de la liaison.','loss','Réarmement manuel requis'),
  usb:()=>alertScreen('G29 déconnecté','Vérifie le câble USB.','Laisse la jante dégagée.','USB','Réarmement manuel requis'),
  ffbLost:()=>alertScreen('FFB interrompu','Voiture toujours armée.','Désarme avant de réactiver le FFB.','drive',[['PS','Désarmer']],orange),
  noImu:()=>startup('FFB INDISPONIBLE','Vérifie l’IMU','Aucune mesure valide.','warning',orange,'OFF'),
  zeroGain:()=>startup('FFB INDISPONIBLE','Gain à zéro','Augmente le gain avec +.','warning',orange,'OFF'),
  fault:()=>alertScreen('Défaut','Vérifie le Rustler et le G29.','Vérifie les branchements.','stop','Réarmement manuel requis'),
  saveError:()=>alertScreen('Sauvegarde','Échec de l’enregistrement.','Vérifie le profil avant de repartir.','stop','Réglages non enregistrés',orange),
  wait:()=>{startup('PRÉPARATION','Patiente un instant','Garde les pédales relâchées.','wait');footer('En attente de la voiture…')},
 };
 for(const [k,f] of Object.entries(actions)){blank();f();save(k,0,52,320,188)}
 blank();box(0,0,320,51,slate);cap('RUSTLER    /    G29',160,32,ice,300,15);box(0,50,320,2,border);
 big('Station hors ligne',160,119,35,white);text('Vérifie la connexion à la S3.',160,155,15,muted,'center');footer('État de la voiture inconnu');save('offline');
 return {sprites,issues}
}
