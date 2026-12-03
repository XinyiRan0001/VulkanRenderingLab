"""Screen walking seams; numpy required. Scores are ranking aids, not acceptance tests."""
import argparse
import csv
import hashlib
import json
import struct
from pathlib import Path
import numpy as np

p = argparse.ArgumentParser(__doc__)
p.add_argument('asset', type=Path)
p.add_argument('feet_csv', type=Path, help='Full-clip sole tracks from AuthoredWalkingTests')
p.add_argument('output', type=Path)
a = p.parse_args()
raw = a.asset.read_bytes()
assert raw[:4] == b'glTF'
length = struct.unpack_from('<I', raw, 12)[0]
doc = json.loads(raw[20:20+length])
offset = 20+length
binary_length, kind = struct.unpack_from('<II', raw, offset)
assert kind == 0x004e4942
blob = raw[offset+8:offset+8+binary_length]
def accessor(index):
    x = doc['accessors'][index]; v = doc['bufferViews'][x['bufferView']]
    if 'sparse' in x: raise ValueError('Sparse accessors are unsupported')
    dtype = np.dtype({5126:'<f4',5125:'<u4',5123:'<u2',5121:'u1'}[x['componentType']])
    n = {'SCALAR':1,'VEC3':3,'VEC4':4,'MAT4':16}[x['type']]
    return np.ndarray((x['count'],n), dtype=dtype, buffer=blob,
        offset=v.get('byteOffset',0)+x.get('byteOffset',0),
        strides=(v.get('byteStride',dtype.itemsize*n),dtype.itemsize)).astype(float)
nodes = doc['nodes']; parents = {c:i for i,n in enumerate(nodes) for c in n.get('children',[])}
joints = doc['skins'][0]['joints']
clip = next(c for c in doc['animations'] if c['name']=='walking')
channels=[]
for c in clip['channels']:
    s=clip['samplers'][c['sampler']]; times=accessor(s['input']).ravel()
    if s.get('interpolation','LINEAR') not in ('LINEAR','STEP'): raise ValueError('Unsupported interpolation')
    values=accessor(s['output']).reshape(len(times),-1)
    channels.append((c['target']['node'],c['target']['path'],times,values,s.get('interpolation','LINEAR')))
start=min(c[2][0] for c in channels); end=max(c[2][-1] for c in channels)
def sample(time):
    t=np.array([n.get('translation',[0,0,0]) for n in nodes],float)
    q=np.array([n.get('rotation',[0,0,0,1]) for n in nodes],float)
    scale=np.array([n.get('scale',[1,1,1]) for n in nodes],float); morph=[]
    for node,path,times,values,mode in channels:
        i=max(0,np.searchsorted(times,time,side='right')-1); j=min(i+1,len(times)-1)
        f=0 if i==j or mode=='STEP' else np.clip((time-times[i])/(times[j]-times[i]),0,1)
        va=values[i]; vb=values[j]
        if path=='rotation':
            va=va/np.linalg.norm(va); vb=vb/np.linalg.norm(vb); dot=np.dot(va,vb)
            if dot<0: vb=-vb; dot=-dot
            theta=np.arccos(np.clip(dot,-1,1))
            value=(1-f)*va+f*vb if dot>.9995 else (np.sin((1-f)*theta)*va+np.sin(f*theta)*vb)/np.sin(theta)
            q[node]=value/np.linalg.norm(value)
        else:
            value=(1-f)*va+f*vb
            if path=='translation':t[node]=value
            elif path=='scale':scale[node]=value
            elif path=='weights':morph.extend(value)
    worlds={}
    def world(i):
        if i in worlds:return worlds[i]
        n=nodes[i]
        if 'matrix' in n: m=np.array(n['matrix']).reshape(4,4,order='F')
        else:
            x,y,z,w=q[i]/np.linalg.norm(q[i]);m=np.eye(4)
            m[:3,:3]=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],
                [2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],
                [2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])@np.diag(scale[i]);m[:3,3]=t[i]
        worlds[i]=world(parents[i])@m if i in parents else m
        return worlds[i]
    return q,np.array([world(i) for i in range(len(nodes))]),np.array(morph)
rows=list(csv.DictReader(a.feet_csv.open()))
assert abs(float(rows[-1]['time'])-(end-start))<1e-4, 'CSV must cover full source clip'
foot_nodes=[next(i for i,n in enumerate(nodes) if n.get('name')==name) for name in ('Foot.L','Foot.R')]
_,first_world,_=sample(start)
local=[]
for side,node in zip(('left','right'),foot_nodes):
    point=np.array([float(rows[0][f'{side}_{axis}']) for axis in 'xyz']+[1])
    local.append(np.linalg.inv(first_world[node])@point)
# 120 intervals match the renderer's trajectory sampling. Both endpoints are non-looping.
times=np.linspace(start,end,121); poses=[sample(t) for t in times]
feet=np.array([[world[node]@point for node,point in zip(foot_nodes,local)] for _,world,_ in poses])[:,:,:3]
# Check the independently evaluated source against the renderer's exported trajectory.
reference=np.array([[[float(r[f'{side}_{axis}']) for axis in 'xyz'] for side in ('left','right')] for r in rows])
reference_error=float(np.max(np.abs(feet-reference)))
assert reference_error<2e-5, f'CPU trajectory mismatch: {reference_error}'
# Add original key times so a promising boundary is not limited to the coarse grid.
times=np.unique(np.round(np.r_[times,*[c[2] for c in channels]],6))
poses=[sample(t) for t in times]
feet=np.array([[world[node]@point for node,point in zip(foot_nodes,local)] for _,world,_ in poses])[:,:,:3]
forward_velocity=np.diff(feet,axis=0)/np.diff(times)[:,None,None]
names=[nodes[j].get('name',str(j)) for j in joints]
velocity=np.gradient(feet,times,axis=0)
def metrics(i,j):
    qa,wa,ma=poses[i];qb,wb,mb=poses[j]
    angles=np.degrees(2*np.arccos(np.clip(np.abs(np.sum(qa[joints]*qb[joints],axis=1)),0,1)))
    gaps=np.linalg.norm(feet[j]-feet[i],axis=1)
    order=np.argsort(angles)[::-1]
    groups={label:float(max([angles[k] for k,n in enumerate(names) if any(s in n for s in terms)] or [0])) for label,terms in {
        'legs':['UpperLeg','LowerLeg','Foot','Toes'], 'arms':['UpperArm','LowerArm','Hand'], 'skirt':['Hem','Skirt','skirt'], 'body':['root','Hips','Spine','Chest','Head']}.items()}
    excursions=np.ptp(feet[i:j+1,:,0],axis=0)
    # Reject short or incomplete movement: each foot must turn in both directions inside the interval.
    full_motion=all(excursions[s]>.5 and np.min(velocity[i+2:j-1,s,0])<-.2 and np.max(velocity[i+2:j-1,s,0])>.2 for s in range(2))
    score=float(max(gaps)/.1+np.sqrt(np.mean(angles**2))/5+max(angles)/20)
    return dict(start=round(float(times[i]-start),6),end=round(float(times[j]-start),6),duration=round(float(times[j]-times[i]),6),score=score,
        foot_gap=gaps.tolist(),foot_velocity_gap=np.linalg.norm(forward_velocity[j-1]-forward_velocity[i],axis=1).tolist(),
        joint_position_max_gap=float(np.max(np.linalg.norm(wa[joints,:3,3]-wb[joints,:3,3],axis=1))),world_matrix_max_gap=float(np.max(np.abs(wa-wb))),joint_rms_degrees=float(np.sqrt(np.mean(angles**2))),joint_max_degrees=float(max(angles)),groups=groups,
        worst_joints=[{'name':names[k],'degrees':float(angles[k])} for k in order[:12]],
        root_position_gap=float(np.linalg.norm(wa[next(k for k,n in enumerate(nodes) if n.get('name')=='root'),:3,3]-wb[next(k for k,n in enumerate(nodes) if n.get('name')=='root'),:3,3])),
        morph_max_gap=float(np.max(np.abs(ma-mb))) if len(ma) else 0,foot_x_excursion=excursions.tolist(),motion_filter=bool(full_motion))
candidates=[]
for i in range(len(times)-1):
    for j in range(i+1,len(times)):
        if times[j]-times[i]<.9:continue
        m=metrics(i,j)
        if m['motion_filter']:candidates.append(m)
candidates.sort(key=lambda c:c['score'])
selected=[]
for c in candidates:
    if all(abs(c['start']-s['start'])+abs(c['end']-s['end'])>.2 for s in selected): selected.append(c)
    if len(selected)==5:break
def quat_delta(a,b):
    # Local shortest-arc angular velocity, radians/second converted below.
    av=-a[:,:3];aw=a[:,3:4];bv=b[:,:3];bw=b[:,3:4]
    xyz=bw*av+aw*bv+np.cross(bv,av);w=(bw*aw-np.sum(bv*av,axis=1,keepdims=True))[:,0]
    sign=np.where(w<0,-1,1);xyz=xyz*sign[:,None];w=w*sign
    length=np.linalg.norm(xyz,axis=1);angle=2*np.arctan2(length,w)
    return xyz/np.maximum(length[:,None],1e-12)*angle[:,None]
for c in selected:
    h=1/240;qs,ws,_=sample(start+c['start']);qn,wn,_=sample(start+c['start']+h)
    qe,we,_=sample(start+c['end']);qp,wp,_=sample(start+c['end']-h)
    point=lambda w:np.array([(w[node]@p)[:3] for node,p in zip(foot_nodes,local)])
    c['foot_velocity_gap_240hz']=np.linalg.norm((point(wn)-point(ws))/h-(point(we)-point(wp))/h,axis=1).tolist()
    gaps=np.degrees(np.linalg.norm((quat_delta(qs[joints],qn[joints])-quat_delta(qp[joints],qe[joints]))/h,axis=1))
    order=np.argsort(gaps)[::-1]
    c['worst_velocity_joints']=[{'name':names[k],'delta_degrees_per_second':float(gaps[k])} for k in order[:8]]
report={'asset':str(a.asset),'sha256':hashlib.sha256(raw).hexdigest(),'clip':'walking','sample_intervals':120,'screen_samples':len(times),
    'trajectory_reference_max_error':reference_error,'eligible_pairs':len(candidates),
    'criteria':'duration >=0.9s, both feet X excursion >0.5 and both forward/backward velocities inside range; heuristic, not proof of a full gait cycle',
    'score':'max foot gap / 0.1 + joint RMS degrees / 5 + max joint degrees / 20; ranking only',
    'baseline':metrics(0,len(times)-1),'candidates':selected}
a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps({'reference_error':reference_error,'eligible_pairs':len(candidates),'baseline':report['baseline'],'candidates':selected},indent=2))
