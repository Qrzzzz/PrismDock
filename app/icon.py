"""Build the native ICO resource from an original rounded prism glyph (stdlib)."""
import math, struct, pathlib
def image(n):
    def sdf(x,y,a,b,r):
        u=abs(x)-a+r
        v=abs(y)-b+r
        return math.hypot(max(0,u),max(0,v))+min(max(u,v),0)-r
    def pixel(x,y):
        d=sdf(x,y,.476,.476,.16)
        if d>0: return (0,0,0,0)
        light=max(0,1-math.hypot(x+.33,y+.38))
        color=(int(25+38*light+40*(y+.5)),int(51+132*light),int(150+100*light))
        if d>-.025: color=(117,209,255)
        if sdf(x,y-.217,.323,.097,.07)<0: color=(181,231,255)
        for cx,cy,r in ((-.197,-.042,.076),(0,-.137,.098),(.197,-.042,.076)):
            if sdf(x-cx,y-cy,r,r,.046)<0: color=(246,253,255)
        return (*color[::-1],255)
    data=bytearray()
    for y in reversed(range(n)):
        for x in range(n):
            px=[pixel((x+(i+.5)/3)/n-.5,(y+(j+.5)/3)/n-.5) for i in range(3) for j in range(3)]
            a=sum(c[-1] for c in px)//255
            data.extend([sum(v[k] for v in px)//max(1,a) for k in range(3)]+[255*a//9])
    return struct.pack("<IiiHHIIiiII",40,n,n*2,1,32,0,len(data),0,0,0,0)+data+bytes(((n+31)//32)*4*n)
sizes=(16,24,32,48,64,128)
images=[image(n) for n in sizes]
offset=6+16*len(sizes)
with pathlib.Path(__file__).with_name("prism.ico").open("wb") as f:
    f.write(struct.pack("<HHH",0,1,len(sizes)))
    for n,data in zip(sizes,images):
        f.write(struct.pack("<BBBBHHII",n,n,0,0,1,32,len(data),offset))
        offset+=len(data)
    for data in images: f.write(data)
