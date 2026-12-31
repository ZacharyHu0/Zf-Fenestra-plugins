/* Fixed plugin-owned card records, using the same serialized Zf wrappers as
 * the core startup journal. Never touch a firmware property or image file. */
typedef struct {uint32_t magic,version,sequence,index,checksum;} BzPreference;
typedef struct {BzPreference record;uint32_t found,slot;} BzPreferenceBest;
static const char preference_paths[2][40]={
    "A:\\FENESTRA\\bat-num-pref0.bin","A:\\FENESTRA\\bat-num-pref1.bin"};
enum { BZ_PREF_OPEN=1,BZ_PREF_READ,BZ_PREF_CLOSE,BZ_PREF_REMOVE,BZ_PREF_WRITE,
    BZ_PREF_VERIFY,BZ_PREF_SEQUENCE };
static uint32_t preference_checksum(const BzPreference *p) {
    const uint8_t *b=(const uint8_t *)p;uint32_t h=2166136261u;
    for(uint32_t i=0;i<offsetof(BzPreference,checksum);++i){h^=b[i];h*=16777619u;}
    return h;
}
/* Invalid/partial records are ignored. I/O or uncertain close is an error,
 * so a later save cannot delete a possibly newer record we failed to read. */
static uint32_t preference_read(uint32_t slot,BzPreference *p,int *valid) {
    *valid=0;
    int32_t fd=FN(0x402e661c,int32_t (*)(const char *,uint32_t,uint32_t))(preference_paths[slot],0,0);
    if((uint32_t)fd==UINT32_C(0x80000010))return 0;
    if(fd<0 || fd==INT32_C(0x7fff0000))return BZ_PREF_OPEN;
    uint8_t data[sizeof(BzPreference)+1u]={0};uint32_t used=0,error=0;
    while(used<sizeof(data)) {
        uint32_t done=0,room=(uint32_t)sizeof(data)-used;
        uint32_t r=FN(0x402e67ec,uint32_t (*)(int32_t,void *,uint32_t,uint32_t *))(fd,data+used,room,&done);
        if(r || done>room){error=BZ_PREF_READ;break;}
        used+=done;if(!done)break;
    }
    uint32_t closed=FN(0x402e667c,uint32_t (*)(int32_t))(fd);
    if(closed)return BZ_PREF_CLOSE;
    if(error)return error;
    if(used!=sizeof(*p))return 0;
    uint8_t *out=(uint8_t *)p;for(uint32_t i=0;i<sizeof(*p);++i)out[i]=data[i];
    *valid=p->magic==UINT32_C(0x425a5052) && p->version==1u && p->sequence &&
        p->index<5u && p->checksum==preference_checksum(p);
    return 0;
}
static uint32_t preference_best(BzPreferenceBest *best) {
    *best=(BzPreferenceBest){0};
    for(uint32_t slot=0;slot<2u;++slot) {
        BzPreference record={0};int valid=0;uint32_t error=preference_read(slot,&record,&valid);
        if(error)return error;
        if(valid && (!best->found || record.sequence>best->record.sequence)) {
            best->record=record;best->found=1;best->slot=slot;
        }
    }
    return 0;
}
/* Returned low word: 0 = no setting, 1..5 = stored index+1.
 * High word reports an I/O stage; the overlay remains usable on failure. */
static uint64_t preference_load(void) {
    BzPreferenceBest best;uint32_t error=preference_best(&best);
    return error?(uint64_t)error<<32:best.found?best.record.index+1u:0;
}
static uint64_t preference_save(uint32_t index) {
    BzPreferenceBest best;uint32_t error=preference_best(&best);
    if(error)return (uint64_t)error<<32;
    if(best.found && best.record.index==index)return index+1u;
    if(best.found && best.record.sequence==UINT32_MAX)return (uint64_t)BZ_PREF_SEQUENCE<<32;
    uint32_t slot=best.found?(best.slot^1u):0u;
    BzPreference old={0};int exists=0;
    /* Probe exactly this path before removal; only an inactive record is
     * removed. A partial file is also safe to replace after a clean read. */
    int32_t fd=FN(0x402e661c,int32_t (*)(const char *,uint32_t,uint32_t))(preference_paths[slot],0,0);
    if(fd>=0 && fd!=INT32_C(0x7fff0000)) {
        if(FN(0x402e667c,uint32_t (*)(int32_t))(fd))return (uint64_t)BZ_PREF_CLOSE<<32;
        exists=1;
    } else if((uint32_t)fd!=UINT32_C(0x80000010))return (uint64_t)BZ_PREF_OPEN<<32;
    if(exists && FN(0x402e6b78,uint32_t (*)(const char *))(preference_paths[slot]))return (uint64_t)BZ_PREF_REMOVE<<32;
    BzPreference record={UINT32_C(0x425a5052),1u,best.found?best.record.sequence+1u:1u,index,0};
    record.checksum=preference_checksum(&record);
    fd=FN(0x402e661c,int32_t (*)(const char *,uint32_t,uint32_t))(preference_paths[slot],0x101u,0);
    if(fd<0 || fd==INT32_C(0x7fff0000))return (uint64_t)BZ_PREF_OPEN<<32;
    uint32_t done=0;
    uint32_t written=FN(0x402e68b0,uint32_t (*)(int32_t,const void *,uint32_t,uint32_t *,void *))(fd,&record,sizeof(record),&done,0);
    uint32_t closed=FN(0x402e667c,uint32_t (*)(int32_t))(fd);
    if(closed)return (uint64_t)BZ_PREF_CLOSE<<32;
    if(written || done!=sizeof(record))return (uint64_t)BZ_PREF_WRITE<<32;
    int valid=0;error=preference_read(slot,&old,&valid);
    if(error)return (uint64_t)error<<32;
    if(!valid || old.sequence!=record.sequence || old.index!=index)return (uint64_t)BZ_PREF_VERIFY<<32;
    return index+1u;
}
