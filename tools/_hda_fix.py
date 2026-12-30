p='kernel/hda.c'
s=open(p,encoding='utf-8').read()
s=s.replace('#define P_PIN_CAPS    0x0E','#define P_PIN_CAPS    0x0C')
s=s.replace('#define P_OUT_AMP     0x10','#define P_OUT_AMP     0x12')
lines=s.split('\n')
out=[]
for L in lines:
    if 'kprintf("[hda]' in L: continue
    if 'if (nid <= 12) kprintf(' in L: continue
    out.append(L)
open(p,'w',encoding='utf-8',newline='\n').write('\n'.join(out))
print('hda fixed')
