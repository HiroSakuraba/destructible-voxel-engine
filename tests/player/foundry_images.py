from pathlib import Path
import csv, math
import numpy as np
from PIL import Image
import sys
folder=Path(sys.argv[1])
profiles=['old','control','spatial','history','both']
totals={k:[] for k in profiles}
previous={}
frames=[*range(108,124),*range(240,248)]
def frame(key,i):
    with Image.open(folder/key/f't{i}.png') as img:
        assert img.size==(1280,720)
        return np.asarray(img.convert('RGB'),dtype=np.float32)
def mse(img):
    return np.mean(img**2,dtype=np.float64)
for i in [1]+frames:
    old=frame('old',i)
    reference=frame('reference',i)
    temporal=frame('history',i)
    for key in profiles:
        current=frame(key,i)
        error=current-reference
        temporalError=0 if i in (1,108,240) else mse(error-previous[key])
        previous[key]=error
        totals[key].append(dict(Frame=i,MSE=mse(error),MAE=np.mean(abs(error),dtype=np.float64),
                                Peak=float(np.max(abs(error))),MotionMSE=temporalError,
                                ChangedFromOld=int(np.any(current!=old,axis=2).sum()),
                                ChangedFromTemporal=int(np.any(current!=temporal,axis=2).sum())))
def save(name,rows):
    with (folder/(name+'.csv')).open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
summary=[]
for key in profiles:
    data=totals[key]
    save(key+'-quality',data)
    rows=data[1:]
    rmse=math.sqrt(sum(row['MSE'] for row in rows)/len(rows))
    row=dict(Profile=key,Frames=len(rows),RMSE=round(rmse,4),PSNR=round(20*math.log10(255/rmse),3) if rmse else 'inf',
             MotionRMSE=round(math.sqrt(sum(v['MotionMSE'] for v in rows)/(len(rows)-2)),4),
             Peak=max(v['Peak'] for v in rows),ChangedFromOld=sum(v['ChangedFromOld'] for v in data),
             ChangedFromTemporal=sum(v['ChangedFromTemporal'] for v in data))
    summary.append(row)
    print(*row.values())
save('quality',summary)

# On a matching build and adapter the adaptive path must preserve every pixel.
for name,field in [('control','ChangedFromOld'),('spatial','ChangedFromOld'),('both','ChangedFromTemporal')]:
    if any(row[field] for row in totals[name]):
        raise SystemExit(f"Pixel mismatch in {name}. Inspect {name}-quality.csv")
for field in ['MSE','MotionMSE']:
    if sum(row[field] for row in totals['both'][1:])>sum(row[field] for row in totals['old'][1:]):
        raise SystemExit(f"Combined path increased {field} against four-sample reference")
print("PASS: exact palette and occupancy checks, image and motion error checks")
