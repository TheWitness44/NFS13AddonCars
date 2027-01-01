"""Compares car files from --wire-damage with their .before_damage copies. The undamaged shape has to be the same.
same_shape.py <car.BNDL>..."""
import sys
from carmesh import *
for p in sys.argv[1:]:
    A,B=({r.id:r for r in Bundle(q).resources} for q in (p+'.before_damage',p)); wa=wf=0; worst=0; n=0; tot0=tot1=0; att=0; uv=0
    for i,r in A.items():
        if r.type!=5: 
            assert all((r.block(k) or b'')==(B[i].block(k) or b'') for k in range(4)); continue
        for a,b in zip(meshes(r),meshes(B[i])):
            assert a['stride']==b['stride'] and a['material']==b['material']; k=len(a['pos'])
            assert np.array_equal(a['pos'],b['pos'][:k])
            def vec(m): t=m['pos'][m['tri']]; return np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0])/2
            va,vb=vec(a),vec(b); worst=max(worst,np.abs(va.sum(0)-vb.sum(0)).max(),abs(np.linalg.norm(va,axis=1).sum()-np.linalg.norm(vb,axis=1).sum())); n+=len(b['pos'])-k; tot0+=len(a['tri']); tot1+=len(b['tri'])
            if not len(b['tri'])>=len(a['tri']): print('fewer tris',hex(i&0xffffffff),len(a['tri']),len(b['tri']))
    print(p[-32:],'points added',n,'tris',tot0,'->',tot1,'largest surface change of a mesh %.6f m2'%worst)
