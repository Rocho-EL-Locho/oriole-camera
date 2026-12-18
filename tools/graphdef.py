"""Minimal TF GraphDef reader (data only, protobuf wire format): graphdef.py <frozen_graph.pb> [--consts]"""
import sys, struct
import numpy as np

def varint(b, i):
    r = 0; s = 0
    while True:
        c = b[i]; i += 1
        r |= (c & 0x7f) << s; s += 7
        if not c & 0x80: return r, i

def fields(b):
    i = 0; n = len(b)
    while i < n:
        k, i = varint(b, i); f, t = k >> 3, k & 7
        if t == 0: v, i = varint(b, i)
        elif t == 1: v = b[i:i + 8]; i += 8
        elif t == 5: v = b[i:i + 4]; i += 4
        elif t == 2:
            l, i = varint(b, i); v = b[i:i + l]; i += l
        else: raise ValueError('wire type %d' % t)
        yield f, t, v

DT = {1: 'float32', 2: 'float64', 3: 'int32', 4: 'uint8', 5: 'int16', 6: 'int8', 7: 'string', 9: 'int64', 10: 'bool', 19: 'float16', 17: 'uint16', 22: 'uint32', 23: 'uint64'}
NP = {1: np.float32, 2: np.float64, 3: np.int32, 4: np.uint8, 5: np.int16, 6: np.int8, 9: np.int64, 10: np.bool_, 19: np.float16}

def shape(b):
    dims = []
    for f, t, v in fields(b):
        if f == 2:
            size = 0
            for f2, t2, v2 in fields(v):
                if f2 == 1: size = v2 - (1 << 64) if v2 >= 1 << 63 else v2
            dims.append(size)
        if f == 3 and v: return None
    return dims

def packed(v, t, kind):
    if t != 2: return [v]
    if kind == 'f': return list(struct.unpack('<%df' % (len(v) // 4), v))
    out = []; i = 0
    while i < len(v):
        x, i = varint(v, i); out.append(x)
    return out

def tensor(b):
    dt = None; shp = []; content = None; fv = []; iv = []; hv = []; sv = []
    for f, t, v in fields(b):
        if f == 1: dt = v
        elif f == 2: shp = shape(v)
        elif f == 4: content = v
        elif f == 5: fv += packed(struct.unpack('<f', v)[0] if t == 5 else v, t, 'f')
        elif f in (6, 10): iv += packed(v, t, 'i')
        elif f == 13: hv += packed(v, t, 'i')
        elif f == 8: sv.append(v)
    n = int(np.prod(shp)) if shp else 1
    if content is not None and dt in NP:
        arr = np.frombuffer(content, dtype=NP[dt]).reshape(shp) if shp else np.frombuffer(content, dtype=NP[dt])
    elif fv: arr = np.full(n, fv[0], np.float32) if len(fv) == 1 else np.array(fv, np.float32)
    elif iv: arr = np.full(n, iv[0]) if len(iv) == 1 else np.array(iv)
    elif hv: arr = np.array(hv, np.uint16).view(np.float16)
    else: arr = None
    if arr is not None and shp and arr.size == n: arr = arr.reshape(shp)
    return {'dtype': DT.get(dt, dt), 'shape': shp, 'value': arr}

def attrval(b):
    for f, t, v in fields(b):
        if f == 2: return v.decode(errors='replace')
        if f == 3: return v - (1 << 64) if v >= 1 << 63 else v
        if f == 4: return struct.unpack('<f', v)[0]
        if f == 5: return bool(v)
        if f == 6: return DT.get(v, v)
        if f == 7: return ('shape', shape(v))
        if f == 8: return tensor(v)
        if f == 1:
            lst = []
            for f2, t2, v2 in fields(v):
                if f2 == 2: lst.append(v2.decode(errors='replace'))
                elif f2 == 3: lst += [x - (1 << 64) if x >= 1 << 63 else x for x in packed(v2, t2, 'i')]
                elif f2 == 4: lst += packed(v2 if t2 == 2 else v2, t2, 'f') if t2 == 2 else [struct.unpack('<f', v2)[0]]
                elif f2 == 6: lst += [DT.get(x, x) for x in packed(v2, t2, 'i')]
                elif f2 == 7: lst.append(('shape', shape(v2)))
            return lst
    return None

def graph(b):
    nodes = []
    for f, t, v in fields(b):
        if f == 1:
            nd = {'name': '', 'op': '', 'input': [], 'attr': {}}
            for f2, t2, v2 in fields(v):
                if f2 == 1: nd['name'] = v2.decode()
                elif f2 == 2: nd['op'] = v2.decode()
                elif f2 == 3: nd['input'].append(v2.decode())
                elif f2 == 4: nd['device'] = v2.decode()
                elif f2 == 5:
                    k = None; val = None
                    for f3, t3, v3 in fields(v2):
                        if f3 == 1: k = v3.decode()
                        elif f3 == 2: val = attrval(v3)
                    nd['attr'][k] = val
            nodes.append(nd)
        elif f == 4:
            pass
        elif f == 2:
            print('# library (FunctionDefLibrary) present, %d bytes' % len(v))
    return nodes

def short(a):
    if isinstance(a, dict):
        v = a['value']
        if v is not None and v.size <= 8: return 'T<%s %s %s>' % (a['dtype'], a['shape'], np.array2string(v.ravel(), precision=5))
        return 'T<%s %s>' % (a['dtype'], a['shape'])
    return repr(a)

if __name__ == '__main__':
    nodes = graph(open(sys.argv[1], 'rb').read())
    for nd in nodes:
        at = {k: short(v) for k, v in nd['attr'].items() if k not in ('T',)}
        print('%-60s %-22s %s %s' % (nd['name'], nd['op'], nd['input'], at))
