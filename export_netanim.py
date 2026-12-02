#!/usr/bin/env python3
"""Exporta entregas DENM para o formato NetAnim 3.108 (não é captura PHY)."""
import argparse
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zlib
from network_replay import Replay, RSU, resolve_prefix


def background(replay, path):
    """PNG de fundo em 1 pixel/metro; NetAnim usa y para baixo."""
    w=h=430
    rows=[]
    b=replay.scene['building']
    for py in range(h):
        line=bytearray(b'\x00')
        y=215-py
        for px in range(w):
            x=px-115
            rgb=(248,250,252)
            if (-100<=x<=300 and -4<=y<=4) or (96<=x<=104 and -200<=y<=200): rgb=(203,213,225)
            if b['enabled'] and b['xmin']<=x<=b['xmax'] and b['ymin']<=y<=b['ymax']: rgb=(167,123,91)
            line.extend(rgb)
        rows.append(bytes(line))
    def chunk(name,data):
        return struct.pack('!I',len(data))+name+data+struct.pack('!I',zlib.crc32(name+data)&0xffffffff)
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!2I5B',w,h,8,2,0,0,0))+
                     chunk(b'IDAT',zlib.compress(b''.join(rows)))+chunk(b'IEND',b''))


def export_netanim(replay):
    path=Path(f'{replay.prefix}-netanim.xml')
    bg=Path(f'{replay.prefix}-netanim-background.png')
    background(replay,bg)
    root=ET.Element('anim',ver='netanim-3.108',filetype='animation')
    root.append(ET.Comment('Replay de entregas da aplicação DENM; timestamps não representam bits/quadros PHY. Coordenada y invertida para exibição.'))
    ids={n:n for n in replay.tracks}; ids[RSU]=max(ids,default=-1)+1
    for node,n in ids.items():
        x,y=replay.position(node,0)
        ET.SubElement(root,'node',id=str(n),sysId='0',locX=str(x),locY=str(-y))
        ET.SubElement(root,'nu',p='d',t='0',id=str(n),descr='RSU DENM' if node==RSU else f'Veiculo {node}')
        color=(37,99,235) if node==RSU else (100,116,139)
        ET.SubElement(root,'nu',p='c',t='0',id=str(n),r=str(color[0]),g=str(color[1]),b=str(color[2]))
        size=5 if node==RSU or replay.active(node,0) else 0
        ET.SubElement(root,'nu',p='s',t='0',id=str(n),w=str(size),h=str(size))
    ET.SubElement(root,'bg',f=str(bg.resolve()),x='-115',y='-215',sx='1',sy='1',o='1')
    timeline=[]
    def add(when,tag,**attrs):
        timeline.append((when,len(timeline),ET.Element(tag,{k:str(v) for k,v in attrs.items()})))
    for node,track in replay.tracks.items():
        for t,x,y in track:
            if replay.active(node,t): add(t,'nu',p='p',t=t,id=ids[node],x=x,y=-y)
        start,stop=replay.windows[node]
        if start<replay.duration: add(start,'nu',p='s',t=start,id=ids[node],w=5,h=5)
        if stop<=replay.duration: add(stop,'nu',p='s',t=stop,id=ids[node],w=0,h=0)
    packet_ids={}
    for e in replay.events:
        t=e['time']; ref=e['reference_ms']; node=e['node']; kind=e['event']
        if kind in ('source_tx','relay_tx'):
            key=(node,ref,e['hop']); uid=len(packet_ids)+1; packet_ids[key]=uid
            add(t,'nu',p='p',t=t,id=ids[node],x=e['x'],y=-e['y'])
            add(t,'pr',uId=uid,fId=ids[node],fbTx=t,
                **{'meta-info':f'DENM application {kind} origin=100000 sequence=1 reference_ms={ref} hop={e["hop"]}'})
            if kind=='relay_tx':
                add(t,'nu',p='c',t=t,id=ids[node],r=217,g=119,b=6)
                add(t+.35,'nu',p='c',t=t+.35,id=ids[node],r=100,g=116,b=139)
        elif kind in ('rx_direct','rx_relay'):
            uid=packet_ids[(e['sender'],ref,e['hop'])]
            add(t,'nu',p='p',t=t,id=ids[node],x=e['x'],y=-e['y'])
            add(t,'wpr',uId=uid,tId=ids[node],fbRx=t,lbRx=t)
    for _,_,element in sorted(timeline,key=lambda e:(e[0],e[1])): root.append(element)
    ET.indent(root)
    ET.ElementTree(root).write(path,encoding='utf-8',xml_declaration=True)
    return path


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('results',type=Path); parser.add_argument('--mode')
    args=parser.parse_args()
    print(export_netanim(Replay(resolve_prefix(args.results,args.mode))))


if __name__=='__main__': main()
