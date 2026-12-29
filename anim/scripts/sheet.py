import cv2,glob,json,sys,numpy as np
d,step,a,b,out=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),int(sys.argv[4]),sys.argv[5];T=json.load(open(d+'.json'));fs=sorted(glob.glob(d+'/f_*.png'))
E=[(5,7),(7,9),(6,8),(8,10),(5,6),(5,11),(6,12),(11,12),(11,13),(13,15),(12,14),(14,16),(15,20),(16,21)];t=[]
for n in range(a,min(b,len(fs)),step):
    r=T[str(n)];h=80;x,y=map(int,r['c']);q=cv2.copyMakeBorder(cv2.imread(fs[n]),h,h,h,h,cv2.BORDER_REPLICATE);y=max(0,min(y,479));x=max(0,min(x,853));c=cv2.resize(q[y:y+160,x:x+160],(400,400),interpolation=cv2.INTER_CUBIC)
    if len(sys.argv)<7:
        k=((np.array(r['xy'])-[x-h,y-h])*2.5).astype(int)
        for i,j in E:cv2.line(c,tuple(map(int,k[i])),tuple(map(int,k[j])),(0,255,0) if i in(5,7,11,13,15) and j!=6 and j!=12 else (0,140,255),3)
    cv2.putText(c,'%d %.2f'%(n,np.mean(r['score'][5:17])),(5,30),0,1,(255,255,255),2);t.append(cv2.resize(c,(200,200),interpolation=cv2.INTER_AREA))
while len(t)%10:t.append(np.zeros_like(t[0]))
cv2.imwrite(out,np.vstack([np.hstack(t[i:i+10]) for i in range(0,len(t),10)]))
