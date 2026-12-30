import subprocess,struct
data=open('SCENE.PTK','rb').read()
def run(d,valid=True):
 p=subprocess.Popen(['./bridge','cpu','-'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
 out=p.communicate(d)[0]
 assert (p.returncode==0)==valid
 return out
size=320*240*2
raw=run(data)
assert len(raw)==33*size and len(data)==768
assert raw[:size]!=raw[-size:]
assert raw[-size:]==run(data[:116]+struct.pack('<4H6H6H',0x3150,1,2,0x1084,5,0,64,0,0,0,6,1,31,0,0,31))[-size:]
for bad in (b'',data[:7],data[:-1],data[116:],data[:116]+data[136:],b'XX'+data[2:],data[:4]+b'\xff\xff'+data[6:]):
 run(bad,False)
def record(*v):return struct.pack('<HHhhhH',*v)
def scene(records):return struct.pack('<4H',0x3150,0,len(records),0)+b''.join(records)
points=[record(1,0,0,0,0,0)]
for j in range(6):
 x,y=[(-30,-30),(30,-30),(0,30)][j%3]
 points.append(record(2,j,x,y,100 if j<3 else 200,0))
faces=[record(3,0,0,1,2,0xf800),record(3,1,3,4,5,31)]
for order in [faces,[record(3,1,0,1,2,0xf800),record(3,0,3,4,5,31)]]:
 assert struct.unpack_from('<H',run(scene(points+order)),(120*320+160)*2)[0]==0xf800
for invalid in [record(2,256,0,0,0,0),record(3,0,0,1,255,1),record(3,0,-1,1,2,0),record(99,0,0,0,0,0)]:
 run(scene(points+[invalid]),False)
print("PASS: deltas, depth, malformed frames, bounds, sequence")
