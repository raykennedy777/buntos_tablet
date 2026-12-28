import sys,gi,glob; gi.require_version('GdkPixbuf','2.0'); from gi.repository import GdkPixbuf as G
d=sys.argv[1]; fs=sorted(glob.glob(d+"/f*.jpg")); L=[]
for f in fs:
    p=G.Pixbuf.new_from_file_at_scale(f,60,34,False); b=p.get_pixels(); r=p.get_rowstride(); L.append([b[y*r+x*p.get_n_channels()+c] for y in range(5,34) for x in range(60) for c in range(3)])
D=lambda a,b:sum(abs(i-j) for i,j in zip(a,b))/len(a)
o=[(D(L[i],L[i-1])+D(L[i],L[i+1])-D(L[i-1],L[i+1]),i) for i in range(1,len(L)-1)]
m=[round(sum(x)/len(x)) for x in L]; print("means",min(m),max(m)); print("single-frame outliers",[(i,round(v,1)) for v,i in sorted(o)[::-1][:20]])
print(d,"BAD",sum(v>8 for v,i in o),"of",len(L))
