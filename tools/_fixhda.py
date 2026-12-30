import io
p='kernel/hda.c'
lines=open(p,encoding='utf-8').read().split('\n')
out=[]
i=0
while i < len(lines):
    L=lines[i]
    if 'kprintf("[hda]' in L and L.count('"')%2==1:
        out.append(L + '\\n' + lines[i+1])
        i += 2
        continue
    out.append(L); i += 1
open(p,'w',encoding='utf-8',newline='\n').write('\n'.join(out))
print('fixed', len(out))
