"""Compare what the engine plays with the clip it was given.

    tumble_cli round_off whip whip whip double_back_tuck --frames pass.json
    python3 engine_vs_clip.py pass.json 2 ../../clips/whip.json 0.100 0.414

Arguments: engine frame dump, index of the element in the pass (0 = round-off), the clip (shared JSON format), the
engine's contact time and flight time for that element (tc and flight columns of the tumble_cli report).
Prints, per engine frame, the same side-view measures for the engine and for the clip at the matching clip time
(contact and flight each stretched to the engine's durations):
  body line  thigh against the hip-to-shoulder line, + piked, - arched (deg)
  knee, arm against trunk, elbow (deg), and the wrist speed relative to the hips (m/s)
"""
import json, sys, numpy as np
import os; sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from tumble_body import Body, S
b=Body()
def measures(o):
    """o: (16,3) segment origins. Returns sagittal measures in degrees."""
    hip=0.5*(o[S['thigh_l']]+o[S['thigh_r']]); knee=0.5*(o[S['shank_l']]+o[S['shank_r']]); ank=0.5*(o[S['foot_l']]+o[S['foot_r']])
    sho=0.5*(o[S['upperarm_l']]+o[S['upperarm_r']]); elb=0.5*(o[S['forearm_l']]+o[S['forearm_r']]); wri=0.5*(o[S['hand_l']]+o[S['hand_r']])
    ang=lambda v:np.arctan2(v[0],v[2])
    w=lambda a:(a+np.pi)%(2*np.pi)-np.pi
    trunk=ang(sho-hip); thigh=ang(hip-knee); shank=ang(knee-ank); uarm=ang(elb-sho); fore=ang(wri-elb)
    # body faces -x: flexion positive when the thigh is in front (toward -x) of the trunk line
    return dict(body=np.degrees(w(thigh-trunk)), knee=np.degrees(w(shank-thigh)), arm=np.degrees(w(trunk+np.pi-uarm)) , elbow=np.degrees(w(fore-uarm)), trunk=np.degrees(trunk), wri=wri, hip=hip, sho=sho, ank=ank)
def clip_meas(path):
    d=json.load(open(path)); out=[]
    for fr in d['frames']:
        R,o=b.fk(np.array(fr['p']),np.array(fr['q']),np.array(fr['a'])); m=measures(o); m['t']=fr['t']; out.append(m)
    return out, d['events']
def eng_meas(path):
    d=json.load(open(path)); out=[]
    for fr in d['frames']:
        o=np.array(fr['seg'])[:,:3]; m=measures(o); m['t']=fr['t']; m['skill']=fr['skill']; m['com']=fr['com']; out.append(m)
    return out, d['skills']
if __name__=='__main__':
    eng,skills=eng_meas(sys.argv[1]); which=int(sys.argv[2]); clip,ev=clip_meas(sys.argv[3]); tc=float(sys.argv[4]); tf=float(sys.argv[5])
    e=[m for m in eng if m['skill']==which]; t0=e[0]['t']
    ct=np.array([m['t'] for m in clip])
    def clip_at(key,t):
        return np.interp(t,ct,np.unwrap(np.radians([m[key] for m in clip]))*180/np.pi)
    print('skill',skills[which],'engine t0 %.3f, %d frames; clip events'%(t0,len(e)),ev)
    print('  t_eng  clip_t | body line (eng clip) | knee (eng clip) | arm-trunk (eng clip) | elbow (eng clip) | wrist speed rel hip m/s (eng)')
    prev=None
    for k,m in enumerate(e):
        te=m['t']-t0
        tcl = te/tc*ev['takeoff'] if te<tc else ev['takeoff']+(te-tc)/tf*(ev['land']-ev['takeoff'])
        rel=m['wri']-m['hip']; 
        sp = np.linalg.norm(rel-prev)/(m['t']-e[k-1]['t']) if prev is not None else 0
        prev=rel
        if k%2==0 or sp>12: print('  %.3f  %.3f | %6.1f %6.1f | %6.1f %6.1f | %6.1f %6.1f | %6.1f %6.1f | %5.1f'%(te,tcl,m['body'],clip_at('body',tcl),m['knee'],clip_at('knee',tcl),m['arm'],clip_at('arm',tcl),m['elbow'],clip_at('elbow',tcl),sp))
