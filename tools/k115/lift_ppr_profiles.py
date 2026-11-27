#!/usr/bin/env python3
"""Lift struct ppr_profile[] and ppr_target_profile[] out of kstuff-dr-1.15-test3
and print them in drakmor/ppr-patch's ppr_profiles.inc format.

Usage: lift_ppr_profiles.py kstuff-1.15-dr-test3-stable.elf > ppr_profiles.inc
The table offsets are specific to that build, sha256
6c3758c2cc84e3aa7e3c41952371fd04e641647d46d03f8d4bea2ab77c16ecf5.
"""
import struct,subprocess,sys
P=sys.argv[1]
d=open(P,'rb').read()
DELTA=0x4000            # file offset - VA for the RW/rodata segment
PROF_OFF,PROF_N,PROF_SZ=0x130500,67,0x190
TGT_OFF,TGT_N=0x1b35b0,108
rel={}
for l in subprocess.run(['readelf','-rW',P],capture_output=True,text=True).stdout.split('\n'):
    p=l.split()
    if len(p)>=4 and p[2]=='R_X86_64_RELATIVE': rel[int(p[0],16)]=int(p[3],16)
def cstr(va):
    o=va+DELTA; return d[o:d.index(b'\0',o)].decode()
ABI={0:'PPR_ABI_LEGACY',1:'PPR_ABI_CURRENT',2:'PPR_ABI_LATE',3:'PPR_ABI_FW13'}
U64=['io_mapped_base','io_file_size','io_mapped_size','io_sram_base','dev_mapped_base','dev_file_size','dev_mapped_size',
     'runtime_cave_va','plaintext_cave_va','helper_va','precheck_normal_va','precheck_special_va','common_error_va',
     'dispatch_native_va','aes_descriptor_va','plaintext_descriptor_va','plaintext_direct_va','plaintext_idma_va',
     'sha_wait_idma_aes_va','sha_authenticate_va','submit_idma_va','common_return_va']
def prof(i):
    o=PROF_OFF+i*PROF_SZ; e=d[o:o+PROF_SZ]
    r={'firmware':struct.unpack_from('<I',e,0)[0],'name':cstr(rel[o-DELTA+8])}
    r['abi'],r['merged_text'],r['cave_in_dev'],pad=struct.unpack_from('<4I',e,0x10); assert pad==0
    for k,v in zip(U64,struct.unpack_from('<22Q',e,0x20)): r[k]=v
    r['call_va']=struct.unpack_from('<10Q',e,0xd0); r['call_stock']=struct.unpack_from('<10I',e,0x120)
    r['aes_site_va']=struct.unpack_from('<2Q',e,0x148); r['aes_site_stock']=struct.unpack_from('<2I',e,0x158)
    r['sha_auth_site_va'],r['sha_auth_site_stock']=struct.unpack_from('<QI',e,0x160)
    r['precheck_va'],r['precheck_stock']=struct.unpack_from('<QI',e,0x170)
    r['dispatch_va'],r['dispatch_stock']=struct.unpack_from('<QI',e,0x180)
    return r
def q(v): return '0x%08xULL'%v
def w(v): return '0x%08xU'%v
def emit(r):
    L=['    {','        .firmware = %s, .name = "%s",'%(w(r['firmware']),r['name']),
       '        .abi = %s, .merged_text = %d,'%(ABI[r['abi']],r['merged_text']),'        .cave_in_dev = %d,'%r['cave_in_dev'],
       '        .io_mapped_base = %s,'%q(r['io_mapped_base']),
       '        .io_file_size = %s, .io_mapped_size = %s,'%(q(r['io_file_size']),q(r['io_mapped_size'])),
       '        .io_sram_base = %s,'%q(r['io_sram_base']),'        .dev_mapped_base = %s,'%q(r['dev_mapped_base']),
       '        .dev_file_size = %s, .dev_mapped_size = %s,'%(q(r['dev_file_size']),q(r['dev_mapped_size']))]
    for k in U64[7:]: L.append('        .%s = %s,'%(k,q(r[k])))
    c=r['call_va']; s=r['call_stock']
    L+=['        .call_va = {','            %s, %s, %s,'%tuple(map(q,c[0:3])),'            %s, %s, %s,'%tuple(map(q,c[3:6])),
        '            %s, %s, %s,'%tuple(map(q,c[6:9])),'            %s,'%q(c[9]),'        },','        .call_stock = {',
        '            %s, %s, %s, %s,'%tuple(map(w,s[0:4])),'            %s, %s, %s, %s,'%tuple(map(w,s[4:8])),
        '            %s, %s,'%tuple(map(w,s[8:10])),'        },',
        '        .aes_site_va = {%s, %s},'%tuple(map(q,r['aes_site_va'])),
        '        .aes_site_stock = {%s, %s},'%tuple(map(w,r['aes_site_stock'])),
        '        .sha_auth_site_va = %s,'%q(r['sha_auth_site_va']),'        .sha_auth_site_stock = %s,'%w(r['sha_auth_site_stock']),
        '        .precheck_va = %s,'%q(r['precheck_va']),'        .precheck_stock = %s,'%w(r['precheck_stock']),
        '        .dispatch_va = %s,'%q(r['dispatch_va']),'        .dispatch_stock = %s,'%w(r['dispatch_stock']),'    },']
    return '\n'.join(L)
TN={0:'PPR_TARGET_ANY',1:'PPR_TARGET_RETAIL',2:'PPR_TARGET_TESTKIT',3:'PPR_TARGET_DEVKIT'}
out=['/* Lifted from kstuff-dr-1.15-test3 by tools/k115/lift_ppr_profiles.py; do not edit manually. */','static const struct ppr_profile ppr_profiles[] = {']
out+=[emit(prof(i)) for i in range(PROF_N)]
out+=['};','','static const struct ppr_target_profile ppr_target_profiles[] = {']
for i in range(TGT_N):
    fw,t,idx=struct.unpack_from('<IIH',d,TGT_OFF+12*i)
    out.append('    { %s, %s, %dU }, /* %s %s */'%(w(fw),TN[t],idx,prof(idx)['name'],TN[t][11:].lower()))
out.append('};')
print('\n'.join(out))
