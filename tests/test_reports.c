#include "protocol.h"
#include "bank.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static unsigned resource_calls, monster_calls;
static uint32_t seen_serial, seen_monster;
static char seen_sender[64];
static uint32_t seen_resources[5];
static uint8_t seen_level, seen_result, seen_hits;

void BankHandleResourceReport(Connection *c, uint32_t serial, const char *sender,
                              uint8_t result, const uint32_t resources[5])
{
    (void)c;
    resource_calls++;
    seen_serial=serial;
    snprintf(seen_sender,sizeof(seen_sender),"%s",sender);
    memcpy(seen_resources,resources,sizeof(seen_resources));
    seen_result=result;
}

void BankHandleMonsterReport(Connection *c, uint32_t serial, uint32_t monster_id,
                             uint8_t level, uint8_t result, uint8_t hits)
{
    (void)c;
    monster_calls++;
    seen_serial=serial;
    seen_monster=monster_id;
    seen_level=level;
    seen_result=result;
    seen_hits=hits;
}

static void put_u8(uint8_t *b,size_t *n,uint8_t v){b[(*n)++]=v;}
static void put_u16(uint8_t *b,size_t *n,uint16_t v){put_u8(b,n,(uint8_t)v);put_u8(b,n,(uint8_t)(v>>8));}
static void put_u32(uint8_t *b,size_t *n,uint32_t v){put_u16(b,n,(uint16_t)v);put_u16(b,n,(uint16_t)(v>>16));}
static void put_u64(uint8_t *b,size_t *n,uint64_t v){put_u32(b,n,(uint32_t)v);put_u32(b,n,(uint32_t)(v>>32));}
static void put_string(uint8_t *b,size_t *n,const char *s){
    size_t len=strlen(s);
    assert(len<128);
    put_u8(b,n,(uint8_t)len);
    memcpy(b+*n,s,len);*n+=len;
}
static void put_header(uint8_t *b,size_t *n,uint32_t serial,uint8_t type){
    put_u8(b,n,8);put_u32(b,n,serial);put_u8(b,n,0);put_u64(b,n,0);put_u8(b,n,type);
}

int main(void)
{
    Connection c;
    uint8_t b[256];
    size_t n=0,i;
    uint32_t amounts[5]={25000000,0,0,0,0};
    memset(&c,0,sizeof(c));

    put_header(b,&n,0x11223344u,1);
    put_u8(b,&n,0);
    put_string(b,&n,"Alice");
    for(i=0;i<5;i++)put_u32(b,&n,amounts[i]);
    RecvResourceHelpReportInfo(&c,b,(uint16_t)n);
    assert(resource_calls==1 && seen_serial==0x11223344u);
    assert(strcmp(seen_sender,"Alice")==0 && seen_resources[0]==25000000u);
    assert(seen_result==0);

    n=0;
    put_header(b,&n,42,5);
    put_u16(b,&n,1);put_u16(b,&n,2);put_u8(b,&n,3);put_u8(b,&n,0);
    put_u16(b,&n,9);put_u16(b,&n,123);put_u8(b,&n,4);
    for(i=0;i<16+10+20+40;i++)put_u8(b,&n,0);
    put_u8(b,&n,7);put_u8(b,&n,9);
    RecvMonsterReportInfo(&c,b,(uint16_t)n);
    assert(monster_calls==1 && seen_serial==42 && seen_monster==123);
    assert(seen_level==4 && seen_result==0 && seen_hits==9);

    puts("report parser tests passed");
    return 0;
}
