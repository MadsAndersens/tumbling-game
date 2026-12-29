import json,numpy as np
from world import world
# segment masses (de Leva male) from joints: list (prox,dist,frac_from_prox,mass) on Halpe26
SEG=[('head',None,None,0,.069),('trunk',None,None,0,.435)]
def com(X):
    m=lambda a,b:X[:,[a,b]].mean(1);sh=m(5,6);hp=m(11,12);hd=X[:,17]*.5+X[:,0]*.5
    c=.0694*hd+.4346*(sh+.5138*(hp-sh))
    for s,e,w,h,k,a,t in((5,7,9,11,13,15,20),(6,8,10,12,14,16,21)):
        L=lambda p,q,f:X[:,p]+f*(X[:,q]-X[:,p])
        c=c+.0271*L(s,e,.5772)+.0162*L(e,w,.4574)+.0061*X[:,w]+.1416*L(h,k,.4095)+.0433*L(k,a,.4459)+.0137*L(a,t,.45)
    return c
if __name__=='__main__':
    for d,fl in(('whip',[(14,21),(28,35),(41,49),(55,57)]),('dbt',[(11,38)])):
        t,X,s,H=world(d);C=com(X)
        for a,b in fl:
            i=np.arange(a,b+1)
            if len(i)<5:continue
            q=np.polyfit(t[i]-t[a],C[i,1],2);r=C[i,1]-np.polyval(q,t[i]-t[a]);v=np.polyfit(t[i],C[i,0],1)[0]
            sc=2*q[0]/9.81
            print(d,a,b,'g px/s2 %.0f -> scale %.1f px/m; resid %.1f px; vx %.2f m/s; vz at start %.2f m/s'%(2*q[0],sc,r.std(),v/sc,-q[1]/sc))
