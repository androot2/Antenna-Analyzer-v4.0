
var c=document.getElementById('c'),x=c.getContext('2d'),o=document.createElement('canvas'),view=0,
ox=(o.width=480,o.height=272,o.getContext('2d')),im=ox.createImageData(480,272),
px=new Uint32Array(im.data.buffer),lut=new Uint32Array(65536),seq=-1,run=1,zoom=2,n=0,kb=0,
t0=Date.now(),st=document.getElementById('st'),pb=document.getElementById('p'),i;
for(i=0;i<65536;i++){var r=i>>11,g=(i>>5)&63,b=i&31;
lut[i]=(0xff000000|(((b*527+23)>>6)<<16)|(((g*259+33)>>6)<<8)|((r*527+23)>>6))>>>0;}
function zm(){c.style.width=(view?272:480)*zoom+'px';document.getElementById('z').textContent=zoom+'x';}
document.getElementById('z').onclick=function(){zoom=zoom%3+1;zm();};
pb.onclick=function(){run=!run;pb.className=run?'':'on';pb.textContent=run?'PAUSE':'RESUME';};
document.getElementById('s').onclick=function(){c.toBlob(function(b){var a=document.createElement('a');
a.href=URL.createObjectURL(b);a.download='eu1ky_'+new Date().toISOString().replace(/[:.]/g,'-')+'.png';a.click();});};
function draw(buf){var d=new Uint8Array(buf),p=16,o=0,N=480*272,h,k,v;
if(d.length<16||d[0]!=69||d[1]!=85)return 0;
while(p<d.length&&o<N){h=d[p++];k=(h&127)+1;
if(h&128){while(k--){px[o++]=lut[d[p]|(d[p+1]<<8)];p+=2;}}
else{v=lut[d[p]|(d[p+1]<<8)];p+=2;while(k--)px[o++]=v;}}
ox.putImageData(im,0,0);show();seq=new DataView(buf).getUint32(8,true);return 1;}
function show(){var w=view?272:480,h=view?480:272;if(c.width!=w||c.height!=h){c.width=w;c.height=h;zm();}
x.imageSmoothingEnabled=false;if(view)x.setTransform(0,1,-1,0,272,0);else x.setTransform(1,0,0,1,0,0);
x.drawImage(o,0,0);x.setTransform(1,0,0,1,0,0);}
function stat(){var t=Date.now();if(t-t0<1000)return;
st.textContent=n?(n*1000/(t-t0)).toFixed(1)+' fps, '+Math.round(kb/n)+' kB/frame':'live, no changes';n=0;kb=0;t0=t;}
function get(){if(!run){setTimeout(get,200);return;}
fetch('/fb?s='+seq,{cache:'no-store'}).then(function(r){
var v=+(r.headers.get('X-View')||0);if(r.status==200&&v!=view){view=v;}
if(r.status==204||r.status==503)return null;if(!r.ok)throw 0;return r.arrayBuffer();})
.then(function(b){if(b&&draw(b)){n++;kb+=b.byteLength/1024;}stat();setTimeout(get,b?40:120);})
.catch(function(){st.textContent='no connection';setTimeout(get,1000);});}
var tq=[],tb=0,down=0,lx=0,ly=0,ka;
function tsend(d,X,Y){var l=tq[tq.length-1];if(d==2&&l&&l.d==2){l.x=X;l.y=Y;}else tq.push({d:d,x:X,y:Y});tfl();}
function tfl(){if(tb||!tq.length)return;var e=tq.shift();tb=1;
fetch('/t?d='+(e.d?1:0)+'&x='+e.x+'&y='+e.y,{cache:'no-store'}).catch(function(){}).then(function(){tb=0;tfl();});}
function pos(e){var r=c.getBoundingClientRect(),
vx=Math.floor((e.clientX-r.left)*c.width/r.width),vy=Math.floor((e.clientY-r.top)*c.height/r.height);
if(view){var t=vx;vx=vy;vy=271-t;}
lx=Math.max(0,Math.min(479,vx));ly=Math.max(0,Math.min(271,vy));}
c.onpointerdown=function(e){e.preventDefault();c.setPointerCapture(e.pointerId);down=1;pos(e);tsend(1,lx,ly);
ka=setInterval(function(){tsend(2,lx,ly);},1000);};
c.onpointermove=function(e){if(!down)return;pos(e);tsend(2,lx,ly);};
c.onpointerup=c.onpointercancel=function(e){if(!down)return;down=0;clearInterval(ka);pos(e);tsend(0,lx,ly);};
c.oncontextmenu=function(e){e.preventDefault();};
var keys={ArrowLeft:'L',ArrowRight:'R',ArrowUp:'U',ArrowDown:'D',' ':'S',p:'P',P:'P'},kt={},kq=[],kb2=0;
function ksend(k,d){kq.push('/k?c='+k+'&d='+d);kfl();}
function kfl(){if(kb2||!kq.length)return;kb2=1;fetch(kq.shift(),{cache:'no-store'}).catch(function(){}).then(function(){kb2=0;kfl();});}
document.onkeydown=function(e){var k=keys[e.key];if(!k||e.ctrlKey||e.altKey||e.metaKey)return;e.preventDefault();
var t=Date.now();if(e.repeat&&t-(kt[k]||0)<700)return;kt[k]=t;ksend(k,1);};
document.onkeyup=function(e){var k=keys[e.key];if(!k)return;e.preventDefault();kt[k]=0;ksend(k,0);};
window.onblur=function(){for(var k in kt)if(kt[k]){kt[k]=0;ksend(k,0);}};
zm();get();
