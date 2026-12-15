/* Native mirror of gm_11 cabinet logic (v39.7). Pure logic: HeapAlloc->malloc,
 * HeapValidate always-true, DebugLog/LogCreated -> counters. Mirrors the
 * production arithmetic exactly: HDR=64, SLOT=64, IDXOFF(cap)=64+cap*64,
 * BYTES(cap)=IDXOFF+cap*12, INIT=256. Tests: grow preserves data, index
 * follows, lookups after grow hit, fill 300 cards crosses INIT, fail-closed
 * drop keeps old block. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned int DWORD;
#define GM_DYN_SLOT_SIZE 64
#define GM_DYN_CAB_INIT 256
#define GM_DYN_CAB_MAGIC 0x474D4342u
#define GM_DYN_CAB_HDR 64
#define GM_DYN_CAB_IDXOFF(cap) (GM_DYN_CAB_HDR + (cap) * GM_DYN_SLOT_SIZE)
#define GM_DYN_CAB_BYTES(cap) (GM_DYN_CAB_IDXOFF(cap) + (cap) * 12)
typedef struct { int type; int idx; int slot; } GmCabIdx;
static int growCount=0, failNext=0, allocFail=0;
static void *xalloc(size_t n){ if(failNext){failNext=0; allocFail++; return NULL;} return calloc(1,n); }
static void *Ensure(void *blk, int need){
    int cap,total;
    if(!blk){ cap=GM_DYN_CAB_INIT; while(cap<need)cap*=2;
        { int sv=failNext; failNext=0; blk=xalloc((size_t)GM_DYN_CAB_BYTES(cap)); failNext=sv; } if(!blk)return NULL;
        *(unsigned*)blk=GM_DYN_CAB_MAGIC; ((int*)blk)[1]=0; ((int*)blk)[2]=cap; return blk; }
    cap=((int*)blk)[2]; total=((int*)blk)[1];
    if(need<=cap) return blk;
    { int ncap=cap*2; void *nb; GmCabIdx *oix,*nix;
      while(ncap<need)ncap*=2;
      nb=xalloc((size_t)GM_DYN_CAB_BYTES(ncap));
      if(!nb) return NULL;
      memcpy(nb,blk,(size_t)GM_DYN_CAB_IDXOFF(cap)+(size_t)total*12);
      oix=(GmCabIdx*)((char*)blk+GM_DYN_CAB_IDXOFF(cap));
      nix=(GmCabIdx*)((char*)nb+GM_DYN_CAB_IDXOFF(ncap));
      memcpy(nix,oix,(size_t)total*12);
      ((int*)nb)[2]=ncap;
      free(blk); growCount++; return nb; }
}
static void *SlotPtr(void *blk,int type,int idx){
    int total=((int*)blk)[1],cap=((int*)blk)[2],i;
    GmCabIdx *ix=(GmCabIdx*)((char*)blk+GM_DYN_CAB_IDXOFF(cap));
    for(i=0;i<total;i++) if(ix[i].type==type&&ix[i].idx==idx){
        if(ix[i].slot<0||ix[i].slot>=cap) return NULL;
        return (void*)((char*)blk+GM_DYN_CAB_HDR+(DWORD)(ix[i].slot*GM_DYN_SLOT_SIZE)); }
    return NULL;
}
static int Create(void **pblk,int type,int idx){
    void *blk=*pblk; int total=blk?((int*)blk)[1]:0;
    void *nb=Ensure(blk,total+1); GmCabIdx *ix; void *slot;
    if(!nb) return -1;
    *pblk=nb; blk=nb; total=((int*)blk)[1];
    slot=(void*)((char*)blk+GM_DYN_CAB_HDR+(DWORD)(total*GM_DYN_SLOT_SIZE));
    ix=(GmCabIdx*)((char*)blk+GM_DYN_CAB_IDXOFF(((int*)blk)[2]));
    ix[total].type=type; ix[total].idx=idx; ix[total].slot=total;
    ((int*)blk)[1]=total+1;
    ((unsigned*)slot)[2]=(unsigned)(0x1000+total);
    ((float*)slot)[3]=(float)type*10.0f+(float)idx;
    ((float*)slot)[9]=(float)idx;
    ((float*)slot)[15]=0.0f; /* v39.7 W15 semantics */
    return total;
}
int main(void){
    void *blk=NULL; int i, ok=1;
    /* fill 300 cards across types (crosses INIT=256 -> one grow) */
    for(i=1;i<=300;i++){ int t=i%16, id=(i-1)/16+1;
        if(Create(&blk,t,id)<0) ok=0; }
    printf("after 300: total=%d cap=%d grows=%d\n",((int*)blk)[1],((int*)blk)[2],growCount);
    if(((int*)blk)[1]!=300||((int*)blk)[2]!=512||growCount!=1) ok=0;
    /* verify every card survived the grow */
    { int found=0;
      for(i=1;i<=300;i++){ int t=i%16, id=(i-1)/16+1; void *s=SlotPtr(blk,t,id);
        if(!s){ ok=0; continue; }
        if(((unsigned*)s)[2]!=(unsigned)(0x1000+(i-1))) ok=0;
        if(((float*)s)[3]!=(float)t*10.0f+(float)id) ok=0;
        if(((float*)s)[15]!=0.0f) ok=0;
        found++; }
      printf("verified %d/300 cards post-grow\n",found); }
    /* grow again: 300 -> 600 (cap 512 -> 1024) */
    for(i=301;i<=600;i++){ int t=i%16, id=(i-1)/16+1;
        if(Create(&blk,t,id)<0) ok=0; }
    printf("after 600: total=%d cap=%d grows=%d\n",((int*)blk)[1],((int*)blk)[2],growCount);
    if(((int*)blk)[2]!=1024||growCount!=2) ok=0;
    { void *s=SlotPtr(blk,7,1); if(!s) ok=0; else if(((unsigned*)s)[2]!=(unsigned)(0x1000+6)) ok=0; }
    /* fail-closed: fill a fresh block exactly to INIT, force the grow
     * alloc to fail; the overflowing create must drop (-1) and leave the
     * block pointer + contents untouched. */
    { void *b2=NULL; void *saved; int j, r;
      for(j=1;j<=256;j++){ if(Create(&b2,j%16,(j-1)/16+1)<0) ok=0; }
      saved=b2; failNext=1;
      r=Create(&b2,3,999);
      printf("forced-grow-fail create=%d blk_same=%d total=%d (expect -1/1/256)\n",r, b2==saved, ((int*)b2)[1]);
      if(r!=-1||b2!=saved||((int*)b2)[1]!=256) ok=0;
      if(!SlotPtr(b2,1,1)) ok=0; /* contents intact after failed grow */
      free(b2); }
    /* fresh alloc with big need (mirrors Ensure first-alloc while(cap<need)) */
    { void *nb=Ensure(NULL,1500); /* failNext preserved for the forced-fail case above */
      printf("first-alloc need=1500: cap=%d (expect 2048)\n",((int*)nb)[2]);
      if(((int*)nb)[2]!=2048) ok=0; free(nb); }
    printf("RESULT %s\n", ok?"PASS":"FAIL");
    return ok?0:1;
}
