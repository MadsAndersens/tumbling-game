import cv2,numpy as np,glob,sys,json
d=sys.argv[1];fs=sorted(glob.glob(d+'/f_*.png'));T=json.load(open(d+'.json')) if d!='clip' else None
out=[];orb=cv2.SIFT_create(1500);pk=None
for i,f in enumerate(fs):
    g=cv2.imread(f,0);m=np.full(g.shape,255,np.uint8);m[:45,680:]=0
    if T:
        x,y=map(int,T[str(i)]['c']);m[max(0,y-75):y+75,max(0,x-75):x+75]=0
    k=orb.detectAndCompute(g,m)
    if pk:
        mt=[a for a,b in cv2.BFMatcher().knnMatch(pk[1],k[1],k=2) if a.distance<.7*b.distance]
        A,inl=cv2.estimateAffinePartial2D(np.float32([pk[0][a.queryIdx].pt for a in mt]),np.float32([k[0][a.trainIdx].pt for a in mt]),ransacReprojThreshold=1.5)
        out.append([float(A[0,2]+(A[0,0]-1)*427+A[0,1]*240),float(A[1,2]+(A[1,1]-1)*240+A[1,0]*427),int(inl.sum()),A.tolist()])
    pk=k
json.dump(out,open(d+'_pan.json','w'));print(d,' '.join(f'{i+1}:{o[0]:.1f}' for i,o in enumerate(out)))
