"""Read-only structural and independent shortest-path checks of real RNG1 packs.

Default test points cover the Oakland starter region. These are software cases,
not travel advice, a closure check or proof that a route is safe/legal today.
"""
import argparse
import hashlib
import heapq
import json
import math
from pathlib import Path
import struct

LIMIT=6*1024*1024
POINTS=((37.8017,-122.2728),(37.8080,-122.2550),(37.8290,-122.2570),(37.7980,-122.2780))


def meters(a,b):
    lat1,lon1,lat2,lon2=map(math.radians,(a[0]/1e6,a[1]/1e6,b[0]/1e6,b[1]/1e6))
    s=math.sin((lat2-lat1)/2)**2+math.cos(lat1)*math.cos(lat2)*math.sin((lon2-lon1)/2)**2
    return 12742017.6*math.asin(min(1,math.sqrt(s)))


def load(path,profile):
    path=Path(path)
    if not 32<=path.stat().st_size<=LIMIT+32:raise ValueError('Invalid routing file size')
    data=path.read_bytes()
    magic,version,nn,ne,nb,ns,mode,digest=struct.unpack_from('<4s7I',data)
    if magic!=b'RNG1' or version!=1 or mode!=profile:raise ValueError('Wrong routing format/profile')
    if not 2<=nn<=120000 or not 1<=ne<=240000 or nb>500000 or not 1<=ns<=256*1024:raise ValueError('Invalid counts')
    if len(data)!=32+nn*16+ne*16+nb*8+ns:raise ValueError('Count/size mismatch')
    checksum=2166136261
    for byte in memoryview(data)[32:]:checksum=((checksum^byte)*16777619)&0xffffffff
    if checksum!=digest:raise ValueError('Checksum mismatch')
    search=nn*16+ne*32+nb*8+ns+16
    peak=search+min(ne+1,16000)*16+ns
    if peak>LIMIT:raise ValueError('Routing memory/geometry limit exceeded')
    nodes=[struct.unpack_from('<iiII',data,32+i*16) for i in range(nn)]
    edges=[struct.unpack_from('<IfII',data,32+nn*16+i*16) for i in range(ne)]
    ban_list=[struct.unpack_from('<II',data,32+(nn+ne)*16+i*8) for i in range(nb)]
    names=data[-ns:]
    if names[0] or names[-1]:raise ValueError('Invalid name table')
    starts={0};at=0
    while at<len(names):
        end=names.index(0,at)
        if end-at>63:raise ValueError('Overlong name')
        names[at:end].decode('utf-8');starts.add(at);at=end+1
    next_edge=0;owners=[]
    for index,(lat,lon,first,count) in enumerate(nodes):
        if abs(lat)>90000000 or abs(lon)>180000000 or first!=next_edge or count>64 or first+count>ne:raise ValueError('Invalid adjacency/coordinates')
        next_edge+=count;owners.extend([index]*count)
    if next_edge!=ne:raise ValueError('Incomplete adjacency')
    for target,length,name,flags in edges:
        if target>=nn or not math.isfinite(length) or not 0<length<=200000 or name not in starts or flags>1:raise ValueError('Invalid edge')
    if ban_list!=sorted(set(ban_list)):raise ValueError('Unsorted/duplicate bans')
    for before,after in ban_list:
        if before>=ne or after>=ne or edges[before][0]!=owners[after]:raise ValueError('Nonadjacent banned turn')
    return dict(nodes=nodes,edges=edges,bans=set(ban_list),search=search,peak=peak,
                sha256=hashlib.sha256(data).hexdigest(),bytes=len(data))


def nearest(graph,point,start):
    eligible=(i for i,node in enumerate(graph['nodes']) if not start or node[3])
    index=min(eligible,key=lambda i:meters(point,graph['nodes'][i][:2]))
    return index,meters(point,graph['nodes'][index][:2])


def shortest(graph,start,goal):
    # Arrival-edge Dijkstra, separately implemented in Python. No firmware
    # heap/cost/parent implementation or converter path solver is imported.
    queue=[(0.0,-1,start)];best={-1:0.0};expanded=0
    while queue:
        cost,incoming,node=heapq.heappop(queue)
        if cost!=best[incoming]:continue
        expanded+=1
        if node==goal:return cost,expanded
        first,count=graph['nodes'][node][2:]
        for edge in range(first,first+count):
            if (incoming,edge) in graph['bans']:continue
            to,length,_,_=graph['edges'][edge];value=cost+length
            if value<best.get(edge,float('inf')):
                best[edge]=value;heapq.heappush(queue,(value,edge,to))
    return None,expanded


def verify(folder,cases_path=None,report_path=None):
    report={'purpose':'Software validation only, not route safety or legal-access advice','profiles':[]}
    cases=[]
    pairs=((0,1),(1,2),(2,3),(3,0),(1,0),(3,2))
    for profile,name in ((1,'driving'),(2,'walking')):
        g=load(Path(folder)/(name+'.rng'),profile);results=[]
        for a,b in pairs:
            requested=[tuple(round(x*1e6) for x in POINTS[i]) for i in (a,b)]
            start,first=nearest(g,requested[0],True);goal,last=nearest(g,requested[1],False)
            if max(first,last)>(100 if profile==1 else 200):raise ValueError(f'{name}: test point outside snapping range')
            # Exact original graph coordinates avoid nearest-node float tie
            # differences between desktop double math and ESP32 float math.
            p,q=g['nodes'][start][:2],g['nodes'][goal][:2]
            start,_=nearest(g,p,True);goal,_=nearest(g,q,False)
            distance,expanded=shortest(g,start,goal)
            cases.append((profile,*p,*q,distance if distance is not None else -1))
            results.append(dict(requested_e6=requested,snapped_e6=[p,q],offset_m=[first,last],
                                connected=distance is not None,reference_meters=distance,reference_expanded=expanded))
        successful=sum(case['connected'] for case in results)
        if successful<2:raise ValueError(f'{name}: too few connected reference cases to validate this test region')
        report['profiles'].append(dict(profile=name,sha256=g['sha256'],file_bytes=g['bytes'],nodes=len(g['nodes']),
            edges=len(g['edges']),bans=len(g['bans']),search_memory_bytes=g['search'],peak_memory_bytes=g['peak'],
            connected_cases=successful,no_route_cases=len(results)-successful,cases=results))
    if cases_path:
        Path(cases_path).write_text(''.join(' '.join(map(str,row))+'\n' for row in cases),encoding='ascii')
    if report_path:Path(report_path).write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(f'Real routing structures/checksums/memory + {len(cases)} independent reference routes: PASS',flush=True)
    return report


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('routing',type=Path);parser.add_argument('--cases',type=Path);parser.add_argument('--report',type=Path)
    args=parser.parse_args()
    try:verify(args.routing,args.cases,args.report)
    except (ValueError,OSError,UnicodeError) as error:parser.exit(1,f'Routing validation failed: {error}\n')
