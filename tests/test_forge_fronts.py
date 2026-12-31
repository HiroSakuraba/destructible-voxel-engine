"""Phase 6 integration checks. Pass the path to dve_inverse_export."""
from pathlib import Path
import struct
import sys
import tempfile

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import forge_coatings as films
import forge_fronts as front


def check(exe, folder):
    for name in films.PRESETS:
        table = films.bake_table(films.preset(name),1.52)
        path = folder/"test.dvefilm"
        films.save_table(path,table)
        data = path.read_bytes()
        assert data[:8]==b"DVEFILM1" and len(data)==392
        loaded = np.frombuffer(data,offset=8,dtype="<u2").reshape(64,3)/65535.
        np.testing.assert_allclose(loaded,table,atol=.5/65535)
        if name=="Bare glass":
            np.testing.assert_allclose(table[0],((1.52-1)/(1.52+1))**2)
            np.testing.assert_allclose(table[-1],1,atol=.001)
        if name=="Beetle shell":
            assert table[0,1]>.6 and table[40,2]>.6 and table[40,0]<.1

    for mode, name in enumerate(front.NAMES):
        speed,sources,t,end=front.bake(exe,mode,32,7,1.)
        assert sources.any() and np.all(t[sources]==0) and np.isinf(t[speed==0]).all()
        q=front.encode(speed,t,end)
        path=folder/"sample.dvefront"
        front.write(path,mode,q)
        assert struct.unpack("<8sHHH",path.read_bytes()[:14])==(b"DVEFRNT1",32,mode,10)
        assert path.stat().st_size==14+2*32**3
        a,b=front.state(q,mode,.1),front.state(q,mode,.72)
        assert np.any(a!=b)
        if mode==1:
            assert (b==3).any() and np.count_nonzero(a)==np.count_nonzero(b)
        else:
            assert np.count_nonzero(a)>np.count_nonzero(b)
        print(name, int(sources.sum()), "sources")

    stock=np.full((16,16,16),2,np.uint8)
    stock[7]=0
    stock[9:12]=20
    mask=np.ones((16,16),np.uint8)
    speed,sources=front.field(0,16,variation=0,stock=stock,mask=mask)
    assert sources.sum()==256 and speed[10,0,0]<speed[14,0,0]
    t=front.solve(exe,speed,sources)
    assert np.isinf(t[:8]).all()
    q=front.encode(speed,t,25)
    np.testing.assert_array_equal(front.snapshot(q,0,1.,stock)[:8],stock[:8])
    assert np.all(stock[15]==2)


if __name__=="__main__":
    with tempfile.TemporaryDirectory() as d:
        check(Path(sys.argv[1]),Path(d))
