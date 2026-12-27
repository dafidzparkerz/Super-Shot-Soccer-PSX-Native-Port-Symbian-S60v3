# MIPS -> C for the game's program and all overlays.  rec.py <disc dir> <funcs.txt> <src dir with the replacements> <out dir>
# Functions named in H(name) or HA(address) in rt.c are not translated: calls go to h_name.
import sys,struct,collections,re,os,glob
disc,funcs,src,out=sys.argv[1:5]
RA=0x03e00008
s16=lambda x:(x&0xffff)-((x&0x8000)<<1)
VALID0={0,2,3,4,6,7,8,9,12,13,16,17,18,19,24,25,26,27,32,33,34,35,36,37,38,39,42,43}
VALIDI={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,18,32,33,34,35,36,37,38,40,41,42,43,46,50,58}
def okw(w): return (w&63) in VALID0 if w>>26==0 else (w>>26) in VALIDI
def isbr(w): return w>>26 in(1,4,5,6,7)
hle=set()
for f in glob.glob(src+'/*.c'):
    hle|=set(re.findall(r'\bHA?\((\w+)\)',open(f).read()))
hle-={'n','a'}
names={};hl={}
for l in open(funcs):
    a,n,nm=l.split()[:3]
    try:a=int(a,16)
    except ValueError: continue
    if int(n)>=8 and '_OBJ_' not in nm and not nm.startswith('gte_'):
        names[a]=nm
        if nm in hle: hl[a]=nm
for h in hle:
    if re.fullmatch('8[0-9a-f]{7}',h): hl[int(h,16)]=h
own={int(h,16) for f in glob.glob(src+'/*.c') for h in re.findall(r'\b(?:HW|ROUTE2?)\((8[0-9a-f]{7})\b',open(f).read())}
missing=[h for h in hle if h not in hl.values()]
if missing: print('replacements without a place:',missing)
class Img:
    def __init__(s,tag,path,skip,base,textend=None):
        b=open(path,'rb').read()[skip:]; s.b=b[:len(b)//4*4]; s.W=struct.unpack('<%dI'%(len(s.b)//4),s.b)
        s.tag=tag;s.base=base;s.end=base+len(s.b);s.textend=textend or s.end;s.entries=set();s.F={};s.tabs=0;s.dyn=[];s.ld=0
    def rd(s,a): return s.W[(a-s.base)>>2]
    def inn(s,a): return s.base<=a<s.textend and a&3==0
exe=Img('f',disc+'/SLUS_014.64',2048,0x80010000,0x800d1000)
ovs=[Img('o'+n,disc+'/ov%s.bin'%n,0,0x80123000) for n in('562','563')]      # numbers of the pieces of BIN/CDALL.BIN
def table(I,a):
    r=I.rd(a)>>21&31; lo=None;n=None
    for k in range(1,30):
        p=a-4*k
        if not I.inn(p): break
        w=I.rd(p);o=w>>26
        if lo is None and o==35 and (w>>16&31)==r: lo=(s16(w),w>>21&31)
        if o==11 and n is None: n=w&0xffff
    if lo is None or n is None: return None
    for k in range(1,16):
        p=a-4*k
        if not I.inn(p): break
        w=I.rd(p)
        if w>>26==15:
            h=(w&0xffff)<<16; rr=w>>16&31; add=0
            for q in range(p+4,a,4):
                v=I.rd(q)
                if v>>26==9 and (v>>21&31)==rr: add=s16(v); break
            t=h+add+lo[0]
            if I.base<=t<I.end and t+4*n<=I.end and all(I.inn(I.rd(t+4*i)) for i in range(n)): return [I.rd(t+4*i) for i in range(n)]
    # the table's address was put into a register far above (GsSortObject4)
    for k in range(1,6):
        w=I.rd(a-4*k)
        if w>>26==0 and (w&63)==33:
            for rr in {w>>21&31,w>>16&31}-{0}:
                for q in range(a-4*k,a-4*400,-4):
                    v=I.rd(q)
                    if v>>26==9 and (v>>16&31)==rr and (v>>21&31)!=29:
                        r2=v>>21&31
                        for z in range(q-4,q-80,-4):
                            y=I.rd(z)
                            if y>>26==15 and (y>>16&31)==r2:
                                t=((y&0xffff)<<16)+s16(v)+lo[0]
                                if I.base<=t<I.end and all(I.inn(I.rd(t+4*i)) for i in range(n)): return [I.rd(t+4*i) for i in range(n)]
                                break
                        break
            break
    return None
def looks(I,a):       # the start of a function: a stack frame, or right after another function's end
    if not I.inn(a) or a<I.base+8: return False
    w=I.rd(a)
    if w==0 or not okw(w): return False
    if w>>16==0x27bd and w&0x8000: return True
    a-=4
    if I.rd(a-4)==RA: return True
    while a-4>I.base and I.rd(a)==0: a-=4
    return I.rd(a-4)==RA or I.rd(a)==RA
class Fn: pass
def walk(I,e):
    f=Fn();f.seen=set();f.lab=set();f.calls=set();f.tabs={};f.ptr=set();st=[e]
    while st:
        a=st.pop();hi={}
        while I.inn(a) and a not in f.seen:
            w=I.rd(a)
            if not okw(w): return None
            f.seen.add(a);o=w>>26;fn=w&63
            if o==15: hi[w>>16&31]=(w&0xffff)<<16
            elif o==9 and (w>>21&31) in hi: f.ptr.add((hi[w>>21&31]+s16(w))&0xffffffff)
            if isbr(w):
                t=a+4+s16(w)*4; f.seen.add(a+4)
                if o==1 and (w>>16&31)&16: f.calls.add(t)
                else: f.lab.add(t); st.append(t)
                a+=8; f.lab.add(a); continue
            if o==2:
                t=(a&0xf0000000)|(w&0x3ffffff)<<2; f.seen.add(a+4)
                if e<=t<e+0x8000 and I.inn(t) and not any(x in I.entries for x in range(e+4,t+4,4)): f.lab.add(t); st.append(t)
                else: f.calls.add(t)
                break
            if o==3: f.calls.add((a&0xf0000000)|(w&0x3ffffff)<<2); f.seen.add(a+4); a+=8; f.lab.add(a); continue
            if o==0 and fn==9: f.seen.add(a+4); a+=8; f.lab.add(a); continue
            if o==0 and fn==8:
                f.seen.add(a+4)
                if w!=RA:
                    T=table(I,a)
                    if T: f.tabs[a]=T; f.lab|=set(T); st+=T
                    else: I.dyn.append(a)
                break
            a+=4
    for a in f.seen:
        w=I.rd(a)
        if w>>26==2: f.lab.add((a&0xf0000000)|(w&0x3ffffff)<<2)
        # delay slot of a load: on the console the next instruction still sees the old value
        if w>>26 in(32,33,35,36,37) and a+4 in f.seen:
            t=w>>16&31;v=I.rd(a+4);vo=v>>26
            if t and vo not in(2,3,15) and ((v>>21&31)==t or (vo in(0,4,5,40,41,43) and (v>>16&31)==t)): I.ld+=1; loads.append((I.tag,hex(a)))
    return f
loads=[]
def jals(I):
    for w in I.W:
        if w>>26==3: yield 0x80000000|(w&0x3ffffff)<<2
exe.entries|={0x800c339c,0x80012d0c}
exe.entries|={a for a in names if exe.inn(a) and exe.rd(a)!=0 and okw(exe.rd(a))}      # some of Sony's functions are only reached through tables
for I in ovs:
    for t in jals(I):
        if I.inn(t) and okw(I.rd(t)): I.entries.add(t)
    for w in I.W:
        if looks(I,w): I.entries.add(w)
# what the program calls in the overlay area is called by address
for t in jals(exe):
    for I in ovs:
        if I.inn(t) and looks(I,t): I.entries.add(t)
for w in exe.W:
    if looks(exe,w): exe.entries.add(w)
allI=[exe]+ovs
# addresses put together by lui and addiu, also in delay slots: starts of tasks and callbacks
for I in allI:
    n=(min(I.textend,I.end)-I.base)//4
    for k in range(n):
        w=I.W[k]
        if w>>26!=15 or (w&0xffff)not in range(0x8001,0x8014): continue
        r=w>>16&31
        for v in I.W[k+1:min(k+24,n)]:
            if v>>26 in(8,9) and (v>>21&31)==r:
                t=(((w&0xffff)<<16)+s16(v))&0xffffffff; J=exe if exe.inn(t) else I
                if looks(J,t): J.entries.add(t)
            if v>>26==15 and (v>>16&31)==r: break
for _ in range(60):
    new=0
    for I in allI:
        for e in list(I.entries):
            if e in I.F: continue
            if I is exe and e in hl: I.F[e]=None; continue
            f=I.F[e]=walk(I,e);new+=1
            if not f: continue
            for t in f.calls|{p for p in f.ptr if looks(exe if exe.inn(p) else I,p)}:
                if I.inn(t): I.entries.add(t)
                elif exe.inn(t): exe.entries.add(t)
    if not new: break
# Whatever lies right behind the end of a function and belongs to none so far is a function too: the start of a task whose address is put together across a branch
# (80048a98: the players stood still), or something only a table knows
def grow():
    while 1:
        new=0
        for I in allI:
            for e in list(I.entries):
                if e in I.F: continue
                if I is exe and e in hl: I.F[e]=None; continue
                f=I.F[e]=walk(I,e);new+=1
                if not f: continue
                for t in f.calls|{p for p in f.ptr if looks(exe if exe.inn(p) else I,p)}:
                    if I.inn(t): I.entries.add(t)
                    elif exe.inn(t): exe.entries.add(t)
        if not new: return
swept=[]
hs=sorted(hl)
def sweep(I):
    cov=set()
    for e,f in I.F.items():
        if f: cov|=f.seen
    a=I.base+8; end=min(I.textend,I.end)
    while a<end:
        if I.rd(a-8)==RA:
            t=a
            while t<end and I.rd(t)==0: t+=4
            if t<end and t not in cov and t not in I.entries and okw(I.rd(t)):
                f=walk(I,t)
                if f and any(I.rd(x)==RA or I.rd(x)>>26==2 for x in f.seen if I.inn(x)): swept.append((I.tag,t)); I.entries.add(t); cov|=f.seen
        a+=4
for I in allI: sweep(I)
grow()
print('found by the sweep:',len(swept),' '.join('%s:%x'%x for x in swept))
def R(n): return 'c->r[%d]'%n if n else '0u'
MASKED=set()        # these are given address 0, which can be read and written on the console
def op(a,w):
    o=w>>26;s,t,d,h,f=w>>21&31,w>>16&31,w>>11&31,w>>6&31,w&63
    S,T=R(s),R(t);im=s16(w);u=w&0xffff;A=('%s%+d'%(S,im) if im else S) if s else '%uu'%(im&0xffffffff)
    if w==0: return ''
    if o==0:
        x={0:f'{T}<<{h}' if h else T,2:f'{T}>>{h}',3:f'(u32)((s32){T}>>{h})',4:f'{T}<<({S}&31)',6:f'{T}>>({S}&31)',7:f'(u32)((s32){T}>>({S}&31))',
           16:'c->hi',18:'c->lo',32:f'{S}+{T}',33:f'{S}+{T}',34:f'{S}-{T}',35:f'{S}-{T}',36:f'{S}&{T}',37:f'{S}|{T}',38:f'{S}^{T}',39:f'~({S}|{T})',
           42:f'(s32){S}<(s32){T}',43:f'{S}<{T}'}.get(f)
        if x: return f'{R(d)}={x};' if d else ''
        return {17:f'c->hi={S};',19:f'c->lo={S};',24:f'MULT({S},{T});',25:f'MULTU({S},{T});',26:f'DIV({S},{T});',27:f'DIVU({S},{T});',12:f'BRK(0x{a:x}u);',13:f'BRK(0x{a:x}u);'}[f]
    k=u<<16
    if u in(0x1f80,0x9f80): k=0x80000000        # scratchpad and chip registers lie in the unused first 64 KB of the console's memory
    x={8:f'{S}+{im}',9:f'{S}+{im}',10:f'(s32){S}<{im}',11:f'{S}<(u32){im}',12:f'{S}&{u}',13:f'{S}|{u}',14:f'{S}^{u}',15:f'0x{k:x}u',
       32:f'(u32)L8S({A})',33:f'(u32)L16S({A})',35:f'L32({A})',36:f'L8({A})',37:f'L16({A})',34:f'LWL({A},{T})',38:f'LWR({A},{T})'}.get(o)
    if x: return f'{R(t)}={x};' if t else ''
    x={40:f'S8({A},{T});',41:f'S16({A},{T});',43:f'S32({A},{T});',42:f'SWL({A},{T});',46:f'SWR({A},{T});'}.get(o)
    if x: return x
    if o==50: return f'GTE_D{t}(L32({A}));'
    if o==58: return f'S32({A},GTE_RD{t}());'
    if o==18:
        if w>>25&1: return f'GTE_CMD(0x{w&0x1ffffff:07x});'
        return {0:f'{R(t)}=GTE_RD{d}();' if t else '',2:f'{R(t)}=GTE_RC({d});' if t else '',4:f'GTE_D{d}({T});',6:f'GTE_C({d},{T});'}.get(s,'BRK(0);')
    if o==16: return f'{R(t)}=0;' if s==0 and t else ''
    raise SystemExit(hex(w))
def fname(I,t):
    if t in hl: return 'h_'+hl[t]
    if t in own: return f'h_{t:08x}'
    if I.inn(t) and I.F.get(t): return f'{I.tag}_{t:08x}'
    if exe.inn(t) and exe.F.get(t): return f'f_{t:08x}'
    return None
def gen(I,e,decl):
    f=I.F[e];L=[];order=sorted(f.seen);slot=set()
    def call(t):
        n=fname(I,t)
        if n: decl.add(n); return n+'(c);'
        return f'DYN(c,0x{t:08x}u);'
    if order[0]!=e: L.append(f'goto L_{e:08x};'); f.lab.add(e)
    for a in order:
        if a in f.lab: L.append(f'L_{a:08x}:;')
        if a in slot and a not in f.lab: continue
        w=I.rd(a);o=w>>26;fn=w&63;nx=a+4
        if not(isbr(w) or o in(2,3) or o==0 and fn in(8,9)):
            L.append(op(a,w))
            if nx not in f.seen: L.append(call(nx)+'return;')
            continue
        if not I.inn(nx) or isbr(I.rd(nx)) or I.rd(nx)>>26 in(2,3): L.append(f'BRK(0x{a:x}u);'); continue
        D=op(nx,I.rd(nx));slot.add(nx);s,t=w>>21&31,w>>16&31
        def go(x): return f'goto L_{x:08x};' if x in f.seen else call(x)+'return;'
        if isbr(w):
            S=R(s);x=a+4+s16(w)*4
            cc={4:f'{S}=={R(t)}',5:f'{S}!={R(t)}',6:f'(s32){S}<=0',7:f'(s32){S}>0',1:f'(s32){S}>=0' if t&1 else f'(s32){S}<0'}[o]
            if x==a and not D: L.append(f'if({cc})BRK(0x{a:x}u);')
            elif o==1 and t&16: L.append(f'{{int q={cc};c->r[31]=0x{a+8:x}u;{D}if(q){{{call(x)}}}}}')
            elif D: L.append(f'{{int q={cc};{D}if(q){{{go(x)}}}}}')
            else: L.append(f'if({cc}){{{go(x)}}}')
        elif o==2: L.append(D+go((a&0xf0000000)|(w&0x3ffffff)<<2))
        elif o==3: L.append(f'c->r[31]=0x{a+8:x}u;{D}{call((a&0xf0000000)|(w&0x3ffffff)<<2)}')
        elif fn==9: L.append(f'{{u32 q={R(s)};{R(w>>11&31)}=0x{a+8:x}u;{D}DYN(c,q);}}')
        elif w==RA: L.append(D+'return;')
        elif a in f.tabs: L.append(f'{{u32 q={R(s)};{D}switch(q){{'+''.join(f'case 0x{x:x}u:goto L_{x:08x};' for x in sorted(set(f.tabs[a])))+f'default:BRK(0x{a:x}u);}}return;}}')
        else: L.append(f'{{u32 q={R(s)};{D}DYN(c,q);return;}}')
        if (isbr(w) or o==3 or fn==9 and o==0) and a+8 not in f.seen: L.append(go(a+8))
    t=f'void {I.tag}_{e:08x}(C*c){{ /* {names.get(e,"") if I is exe else ""} */\n'+'\n'.join(x for x in L if x)+'\n}'
    if I is exe and e in MASKED: t='#pragma push_macro("P")\n#undef P\n#define P(a) PM(a)\n'+t+'\n#pragma pop_macro("P")'
    return t
os.makedirs(out,exist_ok=True)
def write(p,t):
    if not os.path.exists(p) or open(p).read()!=t: open(p,'w').write(t)
for I in allI:
    good=sorted(e for e in I.F if I.F[e]);tab=sorted(good+([a for a in hl] if I is exe else []))
    parts=12 if I is exe else 1
    for k in range(parts):
        mine=good[len(good)*k//parts:len(good)*(k+1)//parts];decl=set();body=[gen(I,e,decl) for e in mine]
        decl|={f'{I.tag}_{e:08x}' for e in mine}
        if k==0: decl|={fname(I,e) for e in tab}
        t='#include "rec.h"\n'+'\n'.join(f'void {d}(C*);' for d in sorted(decl))+'\n'+'\n'.join(body)+'\n'
        if k==0: t+=f'const FnEnt t_{I.tag}[]={{'+''.join(f'{{0x{e:x}u,{fname(I,e)}}},\n' for e in tab)+f'}};const int n_{I.tag}={len(tab)};\n'
        write(f'{out}/{I.tag}{k if parts>1 else ""}.c',t)
    n=len(set().union(*[I.F[e].seen for e in good])) if good else 0
    print(I.tag,'functions',len(good),'instructions',n,'unknown jumps',[hex(x) for x in sorted(set(I.dyn))],'rejected',[hex(e) for e in I.F if not I.F[e] and not(I is exe and e in hl)])
print('loads whose old value is read:',sorted(set(loads)))
write(out+'/ovl.c','#include "rec.h"\n'+''.join(f'extern const FnEnt t_{I.tag}[];extern const int n_{I.tag};' for I in allI)+'\nconst OvlEnt g_ovl[]={'+','.join(f'{{"{I.tag[1:]}",0x{I.base:x}u,t_{I.tag},&n_{I.tag}}}' for I in allI)+f'}};const int g_novl={len(allI)};\n')
