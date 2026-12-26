# Prints the tables of the pen decoder in C, from the fit over all recordings
import sys; sys.argv=['x','none']
import os; os.chdir(sys.path.insert(0,os.environ['SP']) or os.environ['SP'])
exec(open('sparse.py').read().split(chr(10)+"if __name__=='__main__'")[0])
D=step(16,.13,90)
print('/* Cost of each code at each level: { code, cost }, a missing code costs NVT_PEN_COST_MISS */')
print('static const u8 nvt_pen_codes[NVT_PEN_LEVELS][NVT_PEN_CODES][2] = {')
for k,s in enumerate(Sx):
    if s: print('\t[%d] = { %s },'%(k,', '.join('{ 0x%02x, %d }'%x for x in s[:5])))
print('};\n\n/* Cost of the four patterns of the second word at each level */\nstatic const u8 nvt_pen_blocks[NVT_PEN_LEVELS][4] = {')
for k in range(0,64,4): print('\t'+' '.join('{ %s },'%', '.join(map(str,Q[j])) for j in range(k,k+4)))
print('};\n\n/* Cost of a change of the pressure by 8 * n between two words */\nstatic const u8 nvt_pen_step_cost[] = {')
T=[max(0,int(D[min(4095,8*i+3)])) for i in range(96)]
m=max(T); n=T.index(m)+1; T=T[:n]
for k in range(0,n,12): print('\t'+' '.join('%d,'%x for x in T[k:k+12]))
print('};')
