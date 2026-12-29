import json,numpy as np
def times(d,n):
    """Seconds of each frame of a cut of the Worlds broadcast. The frames are not all 0.04 s apart (read from the
    camera pan): whip, dbt and tb (the triple) repeat 0.06, 0.02, 0.04, 0.04, 0.04; dl (the double layout) has one
    long step; ff (the straight full-full) and mi (the Miller) are even."""
    if d in('ff','mi'): return .04*np.arange(n)
    if d=='dl': return np.r_[0,np.cumsum([.06 if i==8 else .04 for i in range(1,n)])]
    long=4 if d=='whip' else 0; st=[]
    for i in range(1,n):
        st.append(.06 if i%5==long else .02 if i%5==(long+1)%5 else .04)
    return np.r_[0,np.cumsum(st)]
def world(d):
    T=json.load(open(d+'.json'));P=json.load(open(d+'_pan.json'));n=len(T);H=[np.eye(3)]
    for i in range(1,n):
        A=np.vstack([P[i-1][3],[0,0,1]]);H.append(H[-1]@np.linalg.inv(A))
    X=[]
    for i in range(n):
        p=np.c_[np.array(T[str(i)]['xy']),np.ones(26)];X.append((p@H[i].T)[:,:2])
    return times(d,n),np.array(X),np.array([T[str(i)]['score'] for i in range(n)]),H
if __name__=='__main__':
    for d in('whip','dbt'):
        t,X,s,H=world(d);hip=X[:,[11,12]].mean(1);ank=X[:,[15,16]].mean(1);toe=X[:,[20,21]].mean(1);sh=X[:,[5,6]].mean(1)
        print(d);print('n t hipx hipy ankx anky toey | torso px, scale of H')
        for i in range(len(t)):print(i,'%.2f %6.0f %5.0f %6.0f %5.0f %5.0f | %4.0f %.3f'%(t[i],*hip[i],*ank[i],toe[i,1],np.hypot(*(sh[i]-hip[i])),np.hypot(H[i][0,0],H[i][1,0])))
