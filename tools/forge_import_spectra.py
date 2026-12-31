"""Prepare the optional local Forge reference pack. Read only trusted source snapshots."""
import json
import math
from pathlib import Path
import sys
import warnings

def responses(folder):
    import zipfile
    cameras={}
    with zipfile.ZipFile(folder/"rawtoaces-data.zip") as archive:
        for name in sorted(archive.namelist()):
            if "/camera/" not in name or not name.endswith(".json"):continue
            obj=json.loads(archive.read(name))
            hdr=obj["header"]
            data=obj["spectral_data"]
            assert data["index"]["main"]==["R","G","B"]
            key=hdr["manufacturer"]+" "+hdr["model"]
            cameras[key]=sorted([[float(w),*v] for w,v in data["data"]["main"].items()])
    if (folder/"ssf-data.zip").exists():
        with zipfile.ZipFile(folder/"ssf-data.zip") as archive:
            path=next(x for x in archive.namelist() if x.endswith("/Z6/spectroscope/Nikon_Z6_ssf.csv"))
            lines=archive.read(path).decode().splitlines()
            cameras["Nikon Z6 / Butcher / CC BY-NC-SA"]=sorted(
                [float(v) for v in line.split(",")] for line in lines if line and not line.startswith("#"))
    return cameras

def build(folder):
    import yaml
    import rdata
    with warnings.catch_warnings():
        warnings.simplefilter("ignore",UserWarning)
        groups=rdata.read_rda(folder/"filters-mspct.rda")
    spectra={}
    for key,frame in groups["filters.mspct"].items():
        samples=sorted([float(w),float(t)] for w,t in frame.itertuples(index=False,name=None)
                       if math.isfinite(w) and math.isfinite(t))
        if len(samples)>1:
            spectra[str(key)]={"samples":samples,"photo":key in groups["photography_filters"]}
    glasses={}
    for file in sorted((folder/"ri/database/data/specs").glob("*/optical/*.yml")):
        data=yaml.load(file.read_text("utf8"),Loader=getattr(yaml,"CSafeLoader",yaml.SafeLoader))["DATA"]
        entry={}
        for part in data:
            if part["type"] in ("tabulated k","tabulated n"):
                rows=[]
                for line in part["data"].strip().splitlines():
                    tokens=line.split()
                    if len(tokens)<2:
                        continue
                    w_val,k_val=float(tokens[0])*1000,float(tokens[1])
                    if math.isfinite(w_val) and math.isfinite(k_val):
                        rows.append([w_val,k_val])
                rows.sort(key=lambda pair:pair[0])
                if rows:
                    entry[part["type"][-1]]=rows
            if part["type"] in ("formula 2","formula 3"):
                entry["formula"]=int(part["type"][-1])
                entry["range"]=list(map(float,part["wavelength_range"].split()))
                entry["c"]=list(map(float,part["coefficients"].split()))
        if entry:
            glasses[file.parents[1].name+"/"+file.stem]=entry
    def read(name):
        return json.loads((folder/name).read_bytes())
    result=dict(responses=responses(folder),spectra=spectra,glasses=glasses,objectives=read("objectives.json"),
                microscopyFilters=read("filters.json"))
    print({key:len(val) for key,val in result.items()})
    if not spectra or not glasses:raise ValueError("Missing source catalogs")
    (folder/"optics.json").write_text(json.dumps(result,allow_nan=False),"utf8")

if __name__=="__main__":
    build(Path(sys.argv[1]))
