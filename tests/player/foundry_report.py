"""Build a self-contained local comparison page beside the captured PNGs."""
import csv
import json
import re
import sys
from pathlib import Path


def generate(folder):
    with (folder/"summary.csv").open() as f:
        rows = list(csv.DictReader(f))
    for r in rows:
        prefix = f"{int(r['frames']):04}-{int(r['run']):02}-"
        r['file'] = prefix+r['case']
        r['base'] = prefix+r['reference']
        for ext in ['.png','.csv','.log']:
            if not (folder/(r['file']+ext)).is_file():
                raise RuntimeError("Missing attachment for "+r["file"])
        def series(key):
            text = (folder/(key+".log")).read_text(errors="replace")
            return [dict(re.findall(r"(\w+)=([\d.]+)", line)) for line in text.splitlines() if line.startswith('sim frame=')]
        a, b = series(r['file']), series(r['base'])
        assert len(a)==len(b)==int(r['frames'])
        for metric in ("smoke","kelvin","count"):
            r[metric] = round(max(abs(float(i[metric])-float(j[metric])) for i,j in zip(a,b)),6)
        print(r['file'],r['smoke'],r['kelvin'],r['count'])
    source = (folder/(rows[0]["file"]+".log")).read_text(errors="replace")
    adapter = re.search(r"precision device=(.+?) hdr=",source).group(1)
    size = re.search(r"render_size=(\d+x\d+)",source).group(1)
    data = json.dumps(dict(rows=rows,adapter=adapter,size=size)).replace('<',r'\u003c')
    (folder/"index.html").write_text(PAGE.replace("/*DATA*/",data),encoding="utf8")


PAGE="""<!doctype html>
<html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Foundry · Simulation comparisons</title>
<style>
*{box-sizing:border-box}body{margin:0 auto;max-width:1130px;padding:2vw;background:#101820;color:#eef4f8;font:15px/1.5 system-ui}h1{font-size:clamp(24px,3vw,38px);margin:6px 0}
a{color:#81e4e2}small,footer{color:#a5bbc9}header,.bar{display:flex;gap:14px;flex-wrap:wrap;align-items:center;justify-content:space-between}b{color:#ffd39b}
figure{position:relative;margin:12px 0;background:#111}img{display:block;width:100%}#new{position:absolute;inset:0}
select,button{border:1px solid #47606b;border-radius:5px;background:#203443;color:inherit;padding:7px;font:inherit;cursor:pointer}
input{flex:1;min-width:90px;accent-color:#ffb560}.table{overflow:auto;margin-top:16px}table{width:100%;border-collapse:collapse;white-space:nowrap;font-variant-numeric:tabular-nums;text-align:right}
th,td{padding:7px 10px;border-bottom:1px solid #30434f}th:first-child,td:first-child{text-align:left}tr.active{background:#16424d}
th{color:#a8c4d3}footer{margin-top:20px}#delta{margin:10px 0;color:#aee3fe}
</style>
<header><div><small>DVE &nbsp; / &nbsp; FOUNDRY &nbsp; / &nbsp; VULKAN COMPUTE</small><h1>Simulation comparisons</h1></div><a href="summary.csv">All timings (CSV)</a></header>
<div class="bar"><span id="setup"></span><label>Checkpoint <select id="check"></select></label></div>
<figure><img id="old" alt="Matching CPU reference"><img id="new" alt="Selected simulation"></figure>
<div class="bar"><b id="base"></b><input id="mix" aria-label="CPU comparison divider" type="range" value="50"><b id="which"></b></div>
<p id="delta"></p>
<div class="bar"><span>Choose a row to compare it with its CPU reference.</span><span><a id="picture">Image</a> · <a id="raw">Frame data</a> · <a id="log">Log</a></span></div>
<div class="table"><table><thead><tr><th>Simulation</th><th>Motion ms</th><th>Gas ms</th><th>Liquid ms</th><th>Frame ms</th><th>PSNR dB</th><th>Yard SSIM</th></tr></thead><tbody id="body"></tbody></table></div>
<footer>Each test uses the same fixed 1/30 s step. Times are medians after three warm-up frames and include transfers and waits. Gas includes CPU sources, lighting preparation and publication. Frame times also include rendering and readback. Headless runs wait for every simulation step.<p>The first three rows use ballistic spray. The other three use a pressure-based liquid and a recirculating inlet. Image metrics compare the last frame against the matching physics on the CPU. PSNR covers all RGB pixels. SSIM uses luminance in 8×8 blocks across the central yard. The divider lets you inspect small changes. Checkpoint differences are expected in turbulent flow.</p></footer>
<script>
const data=/*DATA*/, $=id=>document.getElementById(id);
const labels={reference:'CPU spray',motion:'GPU motion',gas:'GPU gas',water_cpu:'CPU liquid',water_gpu:'GPU liquid',combined:'All GPU'};
$('setup').textContent=data.adapter+'  /  '+data.size+'  /  Reference quality';
const groups=[...new Set(data.rows.map(r=>r.frames+' frames · run '+(Number(r.run)+1)))];
for(const g of groups)$('check').add(new Option(g));
$('check').selectedIndex=groups.length-1;
function reveal(){$('new').style.clipPath='inset(0 0 0 '+$('mix').value+'%)'}
function show(r,line){
 document.querySelectorAll('tbody tr').forEach(q=>q.classList.toggle('active',q===line));
 $('old').src=r.base+'.png';$('new').src=r.file+'.png';
 $('base').textContent=labels[r.reference]; $('which').textContent=labels[r.case];
 $('delta').textContent='Largest differences over the run · peak smoke '+r.smoke+' · hottest cell '+r.kelvin+' K · particle count '+r.count;
 $('log').href=r.file+'.log';$('picture').href=r.file+'.png';$('raw').href=r.file+'.csv';
}
function draw(){
 $('body').replaceChildren();
 for(const r of data.rows.filter(r=>r.frames+' frames · run '+(Number(r.run)+1)===$('check').value)){
  let tr=$('body').insertRow(),button=document.createElement('button');button.textContent=labels[r.case];tr.insertCell().append(button);
  for(const key of ['motion_ms','gas_ms','water_ms','frame_ms','psnr_db','yard_ssim']){
   let value=r[key];tr.insertCell().textContent=(key=='water_ms' && r.reference=='reference')?'—':(key.endsWith('_ms')?Number(value).toFixed(3):value);
  }
  tr.onclick=()=>show(r,tr);if(r.case==='combined')show(r,tr);
 }
}
$('check').onchange=draw;$('mix').oninput=reveal;reveal();draw();
</script></html>"""

if __name__ == "__main__":
    generate(Path(sys.argv[1]))
