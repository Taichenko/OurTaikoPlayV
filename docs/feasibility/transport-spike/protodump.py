"""Prints a generated C# file's embedded FileDescriptorProto as a .proto (numbers, types and oneofs are the descriptor's),
with the summaries the generator copied into the C# as comments."""
import base64, re, sys

TYPES = {1:'double',2:'float',3:'int64',4:'uint64',5:'int32',6:'fixed64',7:'fixed32',8:'bool',9:'string',12:'bytes',13:'uint32',15:'sfixed32',16:'sfixed64',17:'sint32',18:'sint64'}

def fields(b):
    i = 0
    def varint():
        nonlocal i
        n = s = 0
        while True:
            c = b[i]; i += 1
            n |= (c & 127) << s; s += 7
            if c < 128: return n
    while i < len(b):
        k = varint()
        if k & 7 == 0: yield k >> 3, varint()
        elif k & 7 == 2:
            n = varint(); yield k >> 3, b[i:i+n]; i += n
        else: raise ValueError('wire type %d' % (k & 7))

def one(b, n, d=None):
    for k, v in fields(b):
        if k == n: d = v
    return d
def every(b, n): return [v for k, v in fields(b) if k == n]
def text(b, n): return (one(b, n, b'') or b'').decode()

src = open(sys.argv[1], encoding='utf-8-sig').read()
blob = src[src.index('FromBase64String('):]
blob = blob[:blob.index('));')]
f = base64.b64decode(''.join(re.findall(r'"([A-Za-z0-9+/=]*)"', blob)))

def camel(s): return ''.join(p[:1].upper() + p[1:] for p in s.split('_'))
def comment(scope, name):
    m = re.search(r'((?:^[ \t]*///.*\n)+)(?:^[ \t]*\[.*\n)*^[ \t]*public [^\n]*\b' + re.escape(name) + r'\b', scope, re.M)
    if not m: return []
    t = re.sub(r'^[ \t]*///[ ]?', '', m.group(1), flags=re.M)
    t = re.sub(r'</?summary>', '', t)
    t = re.sub(r'<see [^>]*"([^"]*)"\s*/>', r'\1', t)
    t = t.replace('&lt;', '<').replace('&gt;', '>').replace('&amp;', '&')
    return [l.rstrip() for l in t.strip().split('\n') if l.strip()]
def say(lines, pad): return ''.join(pad + '// ' + l + '\n' for l in lines)

pkg = text(f, 2)
out = 'syntax = "%s";\npackage %s;\n' % (text(f, 12) or 'proto2', pkg)
for d in every(f, 3): out += 'import "%s";\n' % d.decode()
out += '\n'
def short(t): return t[len(pkg) + 2:] if t.startswith('.' + pkg + '.') else t
for s in every(f, 6):
    out += 'service %s {\n' % text(s, 1)
    for m in every(s, 2):
        out += '  rpc %s(%s%s) returns (%s%s);\n' % (text(m, 1), 'stream ' if one(m, 5) else '', short(text(m, 2)), 'stream ' if one(m, 6) else '', short(text(m, 3)))
    out += '}\n\n'
def enum(e, pad=''):
    r = pad + 'enum %s {\n' % text(e, 1)
    for v in every(e, 2): r += pad + '  %s = %d;\n' % (text(v, 1), one(v, 2, 0))
    return r + pad + '}\n'
def message(m, pad=''):
    name = text(m, 1)
    at = src.find('public sealed partial class %s ' % name)
    end = src.find('public sealed partial class ', at + 10)
    scope = src[at:end if end > 0 else len(src)]
    head = src[max(0, at - 3000):at + 80]
    head = head[head.rfind('\n  }\n') + 1 if '\n  }\n' in head else 0:]
    r = say(comment(head, name), pad) + pad + 'message %s {\n' % name
    for e in every(m, 4): r += enum(e, pad + '  ')
    for n in every(m, 3): r += message(n, pad + '  ')
    oneofs = [text(o, 1) for o in every(m, 8)]
    was = None
    for q in every(m, 2):
        o = one(q, 9)
        opt = one(q, 17, 0)
        if opt: o = None
        if o != was:
            if was is not None: r += pad + '  }\n'
            if o is not None: r += pad + '  oneof %s {\n' % oneofs[o]
            was = o
        p = pad + ('    ' if o is not None else '  ')
        t = one(q, 5)
        t = TYPES.get(t) or short(text(q, 6))
        cs = camel(text(q, 1))
        c = comment(scope, cs) or comment(scope, cs + '_')
        r += say(c, p) + p + ('repeated ' if one(q, 4) == 3 else 'optional ' if opt else '') + '%s %s = %d;\n' % (t, text(q, 1), one(q, 3))
    if was is not None: r += pad + '  }\n'
    return r + pad + '}\n'
for e in every(f, 5): out += enum(e) + '\n'
for m in every(f, 4): out += message(m) + '\n'
sys.stdout.write(out)
