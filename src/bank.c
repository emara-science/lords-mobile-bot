#include "bank.h"
#include "protocol.h"
#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define JOURNAL "seal_bank.journal"
#define EVENT_MAGIC 0x53424B31u
#define MAX_REQUESTS 2048
#define MAX_HUNTS 8192
#define MAX_ACCOUNTS 1000
#define MAX_SCORES 100

enum { EV_REQUEST=1, EV_REJECT, EV_DEPOSIT_DONE, EV_WITHDRAW_APPROVED,
       EV_WITHDRAW_DONE, EV_WITHDRAW_FAILED, EV_HUNT, EV_DEPOSIT_REPORT };
enum { DEPOSIT=1, WITHDRAW=2 };
enum { PENDING=0, APPROVED, REJECTED, COMPLETED, FAILED };

typedef struct {
    uint32_t magic;
    uint8_t type, resource, request_type, status, level, count;
    uint16_t hits;
    uint32_t request_id;
    uint64_t amount;
    int64_t timestamp;
    char player[14];
    char monster[32];
} BankEvent;
typedef struct { char name[14]; uint64_t balance[5]; } BankAccount;
typedef struct { uint32_t id; char player[14]; uint8_t type, resource, status; uint64_t amount; int64_t created_at; } BankRequest;
typedef struct { char player[14]; uint8_t resource; char type[12]; int64_t delta, timestamp; uint32_t request_id; } CloudBankTransaction;
#define MAX_BANK_TRANSACTIONS 4096
static CloudBankTransaction cloud_transactions[MAX_BANK_TRANSACTIONS];
static size_t cloud_transaction_count;
typedef struct { char player[14], monster[32]; uint8_t level, count, result; uint16_t hits; uint32_t serial, monster_id; int64_t timestamp; } HuntReport;
typedef struct { char name[14]; uint64_t hits; uint32_t reports; } HuntScore;

static BankAccount accounts[MAX_ACCOUNTS];
static BankRequest requests[MAX_REQUESTS];
static HuntReport hunts[MAX_HUNTS];
static size_t account_count, request_count, hunt_count;
static uint32_t next_id=1, pending_withdrawal;
#define MAX_REPORT_IDS 16384
static uint32_t deposit_report_ids[MAX_REPORT_IDS], hunt_report_ids[MAX_REPORT_IDS];
static size_t deposit_report_count, hunt_report_count;
static int initialized;
static uint64_t bank_revision;
static void AddCloudTransaction(const BankEvent *e, const BankRequest *r, const char *type, int sign) {
    CloudBankTransaction *t;
    if (!e || !r || r->amount > (uint64_t)INT64_MAX) return;
    if (cloud_transaction_count >= MAX_BANK_TRANSACTIONS) {
        memmove(cloud_transactions, cloud_transactions + 1,
                (MAX_BANK_TRANSACTIONS - 1) * sizeof(cloud_transactions[0]));
        cloud_transaction_count = MAX_BANK_TRANSACTIONS - 1;
    }
    t = &cloud_transactions[cloud_transaction_count++];
    memset(t, 0, sizeof(*t));
    snprintf(t->player, sizeof(t->player), "%s", r->player);
    snprintf(t->type, sizeof(t->type), "%s", type);
    t->resource = r->resource;
    t->delta = sign > 0 ? (int64_t)r->amount : -(int64_t)r->amount;
    t->timestamp = e->timestamp;
    t->request_id = r->id;
}

static int PlayerNameEqual(const char *a, const char *b) {
    if(!a || !b) return 0;
    while(*a && *b) {
        if(tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}
static const char *ResourceName(unsigned r) {
    static const char *n[]={"food","stone","wood","ore","gold"};
    return r<5?n[r]:"unknown";
}
static int ParseResource(const char *s) {
    if(!s)return -1;
    if(!strcmp(s,"food"))return 0;
    if(!strcmp(s,"stone")||!strcmp(s,"rock"))return 1;
    if(!strcmp(s,"wood"))return 2;
    if(!strcmp(s,"ore"))return 3;
    if(!strcmp(s,"gold"))return 4;
    return -1;
}
static int ParseAmount(const char *s,uint64_t *out) {
    char *end=NULL; unsigned long long v; uint64_t m=1;
    if(!s||!*s||*s=='-')return 0;
    v=strtoull(s,&end,10);
    if(end==s||v==0)return 0;
    if(*end) {
        if(end[1])return 0;
        switch(tolower((unsigned char)*end)) {
            case 'k':m=1000ULL;break; case 'm':m=1000000ULL;break;
            case 'b':m=1000000000ULL;break; default:return 0;
        }
    }
    if((uint64_t)v>UINT64_MAX/m)return 0;
    *out=(uint64_t)v*m; return *out!=0;
}
static BankAccount *FindAccount(const char *name,int create) {
    size_t i;
    for(i=0;i<account_count;i++)if(PlayerNameEqual(accounts[i].name,name))return &accounts[i];
    if(!create||account_count>=MAX_ACCOUNTS)return NULL;
    BankAccount *a=&accounts[account_count++]; memset(a,0,sizeof(*a));
    snprintf(a->name,sizeof(a->name),"%s",name); return a;
}
static BankRequest *FindRequest(uint32_t id) {
    size_t i; for(i=0;i<request_count;i++)if(requests[i].id==id)return &requests[i];
    return NULL;
}
static int SeenReport(const uint32_t *ids, size_t count, uint32_t serial) {
    size_t i;
    for(i=0;i<count;i++) if(ids[i]==serial) return 1;
    return 0;
}
static void ApplyEvent(const BankEvent *e) {
    BankRequest *r; BankAccount *a;
    switch(e->type) {
    case EV_REQUEST:
        if(request_count<MAX_REQUESTS) {
            r=&requests[request_count++]; memset(r,0,sizeof(*r));
            r->id=e->request_id; snprintf(r->player,sizeof(r->player),"%s",e->player);
            r->type=e->request_type; r->resource=e->resource; r->amount=e->amount; r->status=PENDING; r->created_at=e->timestamp;
            if(e->request_id>=next_id)next_id=e->request_id+1;
        } break;
    case EV_REJECT:
        r=FindRequest(e->request_id); if(r&&r->status==PENDING)r->status=REJECTED; break;
    case EV_DEPOSIT_DONE:
        r=FindRequest(e->request_id);
        if(r&&r->status==PENDING&&r->resource<5) {
            a=FindAccount(r->player,1);
            if(a&&UINT64_MAX-a->balance[r->resource]>=r->amount) {
                a->balance[r->resource]+=r->amount; r->status=COMPLETED; AddCloudTransaction(e,r,"deposit",1);
            }
        } break;
    case EV_WITHDRAW_APPROVED:
        r=FindRequest(e->request_id); if(r&&r->status==PENDING)r->status=APPROVED; break;
    case EV_WITHDRAW_DONE:
        r=FindRequest(e->request_id);
        if(r&&r->status==APPROVED&&r->resource<5) {
            a=FindAccount(r->player,0);
            if(a&&a->balance[r->resource]>=r->amount) {
                a->balance[r->resource]-=r->amount; r->status=COMPLETED; AddCloudTransaction(e,r,"withdraw",-1);
            }
        } break;
    case EV_WITHDRAW_FAILED:
        r=FindRequest(e->request_id); if(r&&r->status==APPROVED)r->status=FAILED; break;
    case EV_DEPOSIT_REPORT:
        if(e->amount==0 || deposit_report_count>=MAX_REPORT_IDS ||
           SeenReport(deposit_report_ids,deposit_report_count,(uint32_t)e->amount)) break;
        r=FindRequest(e->request_id);
        if(r && r->type==DEPOSIT && r->status==PENDING && r->resource<5) {
            a=FindAccount(r->player,1);
            if(a && UINT64_MAX-a->balance[r->resource]>=r->amount) {
                a->balance[r->resource]+=r->amount;
                r->status=COMPLETED;
                AddCloudTransaction(e,r,"deposit",1);
                deposit_report_ids[deposit_report_count++]=(uint32_t)e->amount;
            }
        }
        break;
    case EV_HUNT:
        if(e->request_id && (hunt_report_count>=MAX_REPORT_IDS ||
           SeenReport(hunt_report_ids,hunt_report_count,e->request_id))) break;
        if(e->request_id && hunt_report_count<MAX_REPORT_IDS)
            hunt_report_ids[hunt_report_count++]=e->request_id;
        if(hunt_count<MAX_HUNTS) {
            HuntReport *h=&hunts[hunt_count++];
            snprintf(h->player,sizeof(h->player),"%s",e->player);
            snprintf(h->monster,sizeof(h->monster),"%s",e->monster);
            h->level=e->level; h->count=e->count; h->hits=e->hits;
            h->serial=e->request_id; h->result=e->status; h->timestamp=e->timestamp;
            { unsigned id=0; if(sscanf(e->monster,"monster-%u",&id)==1) h->monster_id=id; }
        } break;
    default: break;
    }
}
static int AppendEvent(BankEvent *e) {
    FILE *f; int ok;
    e->magic=EVENT_MAGIC; if(!e->timestamp)e->timestamp=(int64_t)time(NULL);
    f=fopen(JOURNAL,"ab"); if(!f)return 0;
    ok=fwrite(e,sizeof(*e),1,f)==1;
    if(ok)ok=fflush(f)==0;
    if(fclose(f)!=0)ok=0;
    if(ok) { ApplyEvent(e); bank_revision++; }
    return ok;
}
void BankInit(void) {
    FILE *f; BankEvent e;
    if(initialized)return;
    initialized=1;
    f=fopen(JOURNAL,"rb"); if(!f)return;
    while(fread(&e,sizeof(e),1,f)==1) {
        if(e.magic!=EVENT_MAGIC)break;
        ApplyEvent(&e);
    }
    fclose(f);
}
static int IsAdmin(const Connection *c,const char *p) {
    return c&&p&&c->bot.admin_name[0]&&PlayerNameEqual(c->bot.admin_name,p);
}
static int IsMember(const Connection *c,const char *p) {
    size_t i;
    if(!c||!p||!c->alliance_member.data_finished)return 0;
    for(i=0;i<c->alliance_member.count;i++)
        if(PlayerNameEqual(c->alliance_member.member[i].name,p))return 1;
    return 0;
}
static void Help(Connection *c,const char *p) {
    RequestSendMail(c,p,"SEAL Bank",
      "$bank bal [player]\n$bank deposit <resource> <amount>\n"
      "$bank withdraw <resource> <amount>\n$bank queue (admin)\n"
      "$bank approve <id> / $bank reject <id> (admin)\n"
      "$hunt report <monster> <level> <count> <hits>\n$hunt top");
}
static void Balance(Connection *c,const char *actor,const char *target) {
    BankAccount *a; char body[512];
    if(!target||!*target)target=(char *)actor;
    if(!PlayerNameEqual(target,actor)&&!IsAdmin(c,actor)) {
        RequestSendMail(c,actor,"Bank","You can only view your own balance.");return;
    }
    a=FindAccount(target,0);
    if(!a){RequestSendMail(c,actor,"Bank balance","No recorded balance yet.");return;}
    snprintf(body,sizeof(body),"Member: %s\nFood: %" PRIu64 "\nStone: %" PRIu64
      "\nWood: %" PRIu64 "\nOre: %" PRIu64 "\nGold: %" PRIu64,
      target,a->balance[0],a->balance[1],a->balance[2],a->balance[3],a->balance[4]);
    RequestSendMail(c,actor,"Bank balance",body);
}
static void Queue(Connection *c,const char *actor) {
    char body[900]; size_t i,n=0,used=0;
    if(!IsAdmin(c,actor)){RequestSendMail(c,actor,"Bank","Admin only.");return;}
    used+=(size_t)snprintf(body+used,sizeof(body)-used,"Pending bank requests:\n");
    for(i=0;i<request_count&&n<8;i++) {
        BankRequest *r=&requests[i]; if(r->status!=PENDING&&r->status!=APPROVED)continue;
        if(used>=sizeof(body)-100)break;
        used+=(size_t)snprintf(body+used,sizeof(body)-used,"#%u %s %s %" PRIu64 " %s\n",
          r->id,r->type==DEPOSIT?"DEPOSIT":(r->status==APPROVED?"APPROVED/WITHDRAW":"WITHDRAW"),ResourceName(r->resource),r->amount,r->player);
        n++;
    }
    if(!n)snprintf(body+used,sizeof(body)-used,"No pending requests.");
    RequestSendMail(c,actor,"Bank request queue",body);
}
static void StartWithdrawal(Connection *c,const char *actor,uint32_t id) {
    BankRequest *r=FindRequest(id); BankEvent e; uint32_t current=0,reserve=0;
    size_t i;
    if(!r||r->type!=WITHDRAW||r->status!=PENDING) return;
    if(!IsMember(c,actor)) {
        RequestSendMail(c,actor,"Bank","Only active alliance members can withdraw."); return;
    }
    if(r->amount>UINT32_MAX||c->transfer.state!=TRANSFER_IDLE||c->supply_capacity==0) {
        RequestSendMail(c,actor,"Withdrawal pending","The transfer system is busy, amount is too large, or Trading Post capacity is unavailable. Your request remains pending."); return;
    }
    for(i=0;i<request_count;i++) {
        if(requests[i].status==APPROVED && requests[i].type==WITHDRAW) {
            RequestSendMail(c,actor,"Withdrawal pending","Another withdrawal is still being processed. Your request remains pending."); return;
        }
    }
    BankAccount *member_account=FindAccount(r->player,0);
    if(!member_account || r->resource>=5 || member_account->balance[r->resource]<r->amount) {
        RequestSendMail(c,actor,"Insufficient bank balance","Your withdrawal request was saved, but your balance is not sufficient. No resources were sent."); return;
    }
    switch(r->resource) {
      case 0:current=c->resources.food;reserve=c->bank.reserve.food;break;
      case 1:current=c->resources.rock;reserve=c->bank.reserve.rock;break;
      case 2:current=c->resources.wood;reserve=c->bank.reserve.wood;break;
      case 3:current=c->resources.ore;reserve=c->bank.reserve.ore;break;
      case 4:current=c->resources.gold;reserve=c->bank.reserve.gold;break;
      default:return;
    }
    if(current<=reserve||r->amount>(uint64_t)(current-reserve)) {
        RequestSendMail(c,actor,"Withdrawal pending","The bot does not currently have enough available resources after its reserve. Your request remains pending."); return;
    }
    memset(&e,0,sizeof(e));e.type=EV_WITHDRAW_APPROVED;e.request_id=id;
    if(!AppendEvent(&e)){RequestSendMail(c,actor,"Bank","Could not save withdrawal state; no transfer was started.");return;}
    c->transfer.amount=(uint32_t)r->amount;c->transfer.remaining=(uint32_t)r->amount;
    c->transfer.resource_type=(ResourceType)r->resource;
    snprintf(c->transfer.target_name,sizeof(c->transfer.target_name),"%s",r->player);
    c->transfer.state=TRANSFER_FIND_TARGET;pending_withdrawal=id;
    RequestSendMailFmt(c,actor,"Withdrawal processing","Request #%u passed the balance check. Delivery has started automatically.",id);
}
static void NewRequest(Connection *c,const char *p,int type,int resource,uint64_t amount) {
    BankEvent e; uint32_t id=next_id?next_id:1;
    if(strlen(p)>=sizeof(c->transfer.target_name)) {
        RequestSendMail(c,p,"Bank","Your game name is too long for the transfer module.");return;
    }
    if(request_count>=MAX_REQUESTS){RequestSendMail(c,p,"Bank","Request journal is full.");return;}
    memset(&e,0,sizeof(e));e.type=EV_REQUEST;e.request_id=id;e.request_type=(uint8_t)type;
    e.resource=(uint8_t)resource;e.amount=amount;snprintf(e.player,sizeof(e.player),"%s",p);
    if(!AppendEvent(&e)){RequestSendMail(c,p,"Bank","Could not save request.");return;}
    if(type==WITHDRAW) {
        StartWithdrawal(c,p,id);
        return;
    }
    RequestSendMailFmt(c,p,"Bank request #%u",
      "Recorded deposit of %" PRIu64 " %s. Send the resources in-game; credit is added only after receipt is verified.",
      id,amount,ResourceName((unsigned)resource));
}
static void Approve(Connection *c,const char *actor,uint32_t id) {
    BankRequest *r=FindRequest(id); BankEvent e; uint32_t current=0,reserve=0;
    if(!IsAdmin(c,actor)){RequestSendMail(c,actor,"Bank","Admin only.");return;}
    if(!r||r->status!=PENDING){RequestSendMail(c,actor,"Bank","Request not found or not pending.");return;}
    memset(&e,0,sizeof(e));e.request_id=id;
    if(r->type==WITHDRAW) {
        StartWithdrawal(c,actor,id);
        return;
    }
    if(r->type==DEPOSIT) {
        e.type=EV_DEPOSIT_DONE;
        if(!AppendEvent(&e)){RequestSendMail(c,actor,"Bank","Could not save deposit confirmation.");return;}
        RequestSendMailFmt(c,actor,"Deposit confirmed","Request #%u credited to %s: %" PRIu64 " %s.",
          id,r->player,r->amount,ResourceName(r->resource));
        RequestSendMailFmt(c,r->player,"Deposit confirmed","Your deposit #%u was verified and added to your balance.",id);
        return;
    }
    if(r->amount>UINT32_MAX||c->transfer.state!=TRANSFER_IDLE||c->supply_capacity==0) {
        RequestSendMail(c,actor,"Bank","Transfer busy, amount too large, or Trading Post capacity unavailable.");return;
    }
    size_t i;
    for(i=0;i<request_count;i++) {
        if(requests[i].status==APPROVED && requests[i].type==WITHDRAW) {
            RequestSendMail(c,actor,"Bank","Another withdrawal is still unresolved. Reconcile it before approving a new one.");return;
        }
    }
    BankAccount *member_account=FindAccount(r->player,0);
    if(!member_account || r->resource>=5 || member_account->balance[r->resource]<r->amount) {
        RequestSendMail(c,actor,"Bank","Member ledger balance is insufficient for this withdrawal.");return;
    }
    switch(r->resource) {
      case 0:current=c->resources.food;reserve=c->bank.reserve.food;break;
      case 1:current=c->resources.rock;reserve=c->bank.reserve.rock;break;
      case 2:current=c->resources.wood;reserve=c->bank.reserve.wood;break;
      case 3:current=c->resources.ore;reserve=c->bank.reserve.ore;break;
      case 4:current=c->resources.gold;reserve=c->bank.reserve.gold;break;
      default:return;
    }
    if(current<=reserve||r->amount>(uint64_t)(current-reserve)) {
        RequestSendMail(c,actor,"Bank","Not enough bot resources after configured reserve.");return;
    }
    e.type=EV_WITHDRAW_APPROVED;
    if(!AppendEvent(&e)){RequestSendMail(c,actor,"Bank","Could not save approval.");return;}
    c->transfer.amount=(uint32_t)r->amount;c->transfer.remaining=(uint32_t)r->amount;
    c->transfer.resource_type=(ResourceType)r->resource;
    snprintf(c->transfer.target_name,sizeof(c->transfer.target_name),"%s",r->player);
    c->transfer.state=TRANSFER_FIND_TARGET;pending_withdrawal=id;
    RequestSendMailFmt(c,actor,"Withdrawal approved","Request #%u: delivery of %" PRIu64 " %s to %s started.",
      id,r->amount,ResourceName(r->resource),r->player);
    RequestSendMailFmt(c,r->player,"Withdrawal approved","Request #%u approved. Delivery has started.",id);
}
static void Reject(Connection *c,const char *actor,uint32_t id) {
    BankRequest *r=FindRequest(id);BankEvent e;
    if(!IsAdmin(c,actor)){RequestSendMail(c,actor,"Bank","Admin only.");return;}
    if(!r||r->status!=PENDING){RequestSendMail(c,actor,"Bank","Request not found or not pending.");return;}
    memset(&e,0,sizeof(e));e.type=EV_REJECT;e.request_id=id;
    if(!AppendEvent(&e)){RequestSendMail(c,actor,"Bank","Could not save rejection.");return;}
    RequestSendMailFmt(c,actor,"Request rejected","Request #%u rejected.",id);
    RequestSendMailFmt(c,r->player,"Bank request rejected","Your request #%u was rejected.",id);
}
static void ReconcileWithdrawal(Connection *c,const char *actor,uint32_t id,const char *result) {
    BankRequest *r=FindRequest(id); BankEvent e;
    if(!IsAdmin(c,actor)){RequestSendMail(c,actor,"Bank","Admin only.");return;}
    if(!r||r->type!=WITHDRAW||r->status!=APPROVED) {
        RequestSendMail(c,actor,"Bank","Only an approved withdrawal can be reconciled.");return;
    }
    if(pending_withdrawal==id && c->transfer.state!=TRANSFER_IDLE &&
       c->transfer.state!=TRANSFER_COMPLETE && c->transfer.state!=TRANSFER_FAILED) {
        RequestSendMail(c,actor,"Bank","A transfer is still active. Wait for it to finish before reconciliation.");return;
    }
    memset(&e,0,sizeof(e));e.request_id=id;
    if(!strcmp(result,"done")) e.type=EV_WITHDRAW_DONE;
    else if(!strcmp(result,"failed")) e.type=EV_WITHDRAW_FAILED;
    else {RequestSendMail(c,actor,"Bank usage","$bank reconcile <id> done|failed");return;}
    if(!AppendEvent(&e)){RequestSendMail(c,actor,"Bank","Could not save reconciliation.");return;}
    if(pending_withdrawal==id)pending_withdrawal=0;
    RequestSendMailFmt(c,actor,"Withdrawal reconciled","Request #%u marked %s.",id,result);
    RequestSendMailFmt(c,r->player,"Withdrawal status updated","Request #%u marked %s by the bank administrator.",id,result);
}
static void HuntReportCommand(Connection *c,const char *p,const char *monster,
                              unsigned level,unsigned count,unsigned hits) {
    BankEvent e;
    if(!IsMember(c,p)){RequestSendMail(c,p,"Hunt report","Roster not loaded or player is not in this alliance.");return;}
    if(!monster||strlen(monster)<2||strlen(monster)>=sizeof(e.monster)||
       strpbrk(monster,"|,;")||level<1||level>5||count<1||count>100||hits<1||hits>1000) {
        RequestSendMail(c,p,"Hunt report","Usage: $hunt report monster 3 1 5");return;
    }
    if(hunt_count>=MAX_HUNTS){RequestSendMail(c,p,"Hunt report","Hunt log is full.");return;}
    memset(&e,0,sizeof(e));e.type=EV_HUNT;e.level=(uint8_t)level;e.count=(uint8_t)count;
    e.hits=(uint16_t)hits;snprintf(e.player,sizeof(e.player),"%s",p);
    snprintf(e.monster,sizeof(e.monster),"%s",monster);
    if(!AppendEvent(&e)){RequestSendMail(c,p,"Hunt report","Could not save report.");return;}
    RequestSendMailFmt(c,p,"Hunt report saved","%s Lv.%u x%u, %u hits recorded.",monster,level,count,hits);
}
static void HuntTop(Connection *c,const char *p) {
    HuntScore s[MAX_SCORES];size_t n=0,i,j,used=0;char body[1000];
    memset(s,0,sizeof(s));
    for(i=0;i<hunt_count;i++) {
        for(j=0;j<n;j++)if(PlayerNameEqual(s[j].name,hunts[i].player))break;
        if(j==n){if(n>=MAX_SCORES)continue;snprintf(s[j].name,sizeof(s[j].name),"%s",hunts[i].player);n++;}
        s[j].hits+=hunts[i].hits;s[j].reports++;
    }
    for(i=0;i<n;i++)for(j=i+1;j<n;j++)if(s[j].hits>s[i].hits){HuntScore t=s[i];s[i]=s[j];s[j]=t;}
    used=(size_t)snprintf(body,sizeof(body),"Hunt leaderboard (reported hits):\n");
    if(!n)snprintf(body+used,sizeof(body)-used,"No reports yet.");
    for(i=0;i<n&&i<10&&used<sizeof(body)-80;i++)
        used+=(size_t)snprintf(body+used,sizeof(body)-used,"%u. %s - %" PRIu64 " hits (%u reports)\n",
          (unsigned)(i+1),s[i].name,s[i].hits,s[i].reports);
    RequestSendMail(c,p,"Alliance hunt leaderboard",body);
}
void BankHandleCommand(Connection *c,const char *player,const char *command) {
    char sub[24]={0},a[40]={0},b[40]={0},d[40]={0},e[40]={0};
    uint64_t amount;unsigned long id;char *end;int resource;
    if(!c||!player||!command)return;
    BankInit();
    if(!strncmp(command,"bank",4)&&(command[4]=='\0'||command[4]==' ')) {
        const char *args=command+4;while(*args==' ')args++;
        if(sscanf(args,"%23s %39s %39s",sub,a,b)<1){Help(c,player);return;}
        if(!strcmp(sub,"help")){Help(c,player);return;}
        if(!strcmp(sub,"bal")||!strcmp(sub,"balance")){Balance(c,player,a);return;}
        if(!strcmp(sub,"queue")){Queue(c,player);return;}
        if(!strcmp(sub,"deposit")||!strcmp(sub,"withdraw")) {
            resource=ParseResource(a);
            if(resource<0||!ParseAmount(b,&amount)){RequestSendMail(c,player,"Bank usage","$bank deposit food 25m\n$bank withdraw stone 5m");return;}
            if(!IsMember(c,player)){RequestSendMail(c,player,"Bank","Roster not loaded or you are not a member.");return;}
            NewRequest(c,player,!strcmp(sub,"deposit")?DEPOSIT:WITHDRAW,resource,amount);return;
        }
        if(!strcmp(sub,"approve")||!strcmp(sub,"reject")||!strcmp(sub,"reconcile")) {
            id=strtoul(a,&end,10);
            if(!a[0]||end==a||*end||!id||id>UINT32_MAX){
                RequestSendMail(c,player,"Bank usage","$bank approve <id> | reject <id> | reconcile <id> done|failed");return;
            }
            if(!strcmp(sub,"approve"))Approve(c,player,(uint32_t)id);
            else if(!strcmp(sub,"reject"))Reject(c,player,(uint32_t)id);
            else ReconcileWithdrawal(c,player,(uint32_t)id,b);
            return;
        }
        Help(c,player);return;
    }
    if(!strncmp(command,"hunt",4)&&(command[4]=='\0'||command[4]==' ')) {
        const char *args=command+4;while(*args==' ')args++;
        if(sscanf(args,"%23s %39s %39s %39s %39s",sub,a,b,d,e)<1){Help(c,player);return;}
        if(!strcmp(sub,"top")||!strcmp(sub,"leaderboard")){HuntTop(c,player);return;}
        if(!strcmp(sub,"report")) {
            char *p1,*p2,*p3;unsigned long lv=strtoul(b,&p1,10),ct=strtoul(d,&p2,10),ht=strtoul(e,&p3,10);
            if(!a[0]||p1==b||*p1||p2==d||*p2||p3==e||*p3){RequestSendMail(c,player,"Hunt usage","$hunt report monster 3 1 5");return;}
            HuntReportCommand(c,player,a,(unsigned)lv,(unsigned)ct,(unsigned)ht);return;
        }
        Help(c,player);
    }
}

void BankHandleResourceReport(Connection *c, uint32_t serial, const char *sender,
                              uint8_t result, const uint32_t resources[5])
{
    size_t i, j, nonzero=0, match_count=0;
    int resource=-1;
    BankRequest *match=NULL;
    BankEvent e;

    if(!c || !serial || !sender || !*sender || !resources) return;
    BankInit();
    if(result!=0 || !IsMember(c,sender)) return;

    for(i=0;i<5;i++) {
        if(resources[i]) { nonzero++; resource=(int)i; }
    }
    if(nonzero!=1 || resource<0) return;

    for(i=0;i<request_count;i++) {
        BankRequest *r=&requests[i];
        if(r->type==DEPOSIT && r->status==PENDING &&
           r->resource==(uint8_t)resource && r->amount==resources[resource] &&
           PlayerNameEqual(r->player,sender)) {
            match=r; match_count++;
        }
    }
    /* A report is credited only when exactly one pending request matches all fields. */
    if(match_count!=1 || SeenReport(deposit_report_ids,deposit_report_count,serial))
        return;

    memset(&e,0,sizeof(e));
    e.type=EV_DEPOSIT_REPORT;
    e.request_id=match->id;
    e.amount=serial; /* EV_DEPOSIT_REPORT stores the report serial here for replay-safe dedupe. */
    if(!AppendEvent(&e)) return;

    RequestSendMailFmt(c,sender,"Deposit verified",
        "Game report #%u matched your pending deposit request #%u. The resources were credited.",
        serial,match->id);
    for(j=0;j<request_count;j++) {
        if(requests[j].id==match->id) {
            if(c->bot.admin_name[0]) RequestSendMailFmt(c,c->bot.admin_name,"Bank deposit credited",
                "Report #%u verified %s: %" PRIu64 " %s (request #%u).",
                serial,sender,match->amount,ResourceName(match->resource),match->id);
            break;
        }
    }
}

void BankHandleMonsterReport(Connection *c, uint32_t serial, uint32_t monster_id,
                             uint8_t level, uint8_t result, uint8_t hits)
{
    BankEvent e;
    if(!c || !serial || !c->player.name[0] || level<1 || level>5 || !hits)
        return;
    BankInit();
    if(SeenReport(hunt_report_ids,hunt_report_count,serial)) return;

    memset(&e,0,sizeof(e));
    e.type=EV_HUNT;
    e.request_id=serial; /* non-zero report serial makes this record idempotent. */
    e.status=result;
    e.level=level;
    e.count=(result==0)?1:0;
    e.hits=hits;
    snprintf(e.player,sizeof(e.player),"%s",c->player.name);
    snprintf(e.monster,sizeof(e.monster),"monster-%u",monster_id);
    if(AppendEvent(&e))
        printf("[HUNT] Recorded game report #%u for %s, monster %u Lv.%u, result=%u, hits=%u\n",
               serial,c->player.name,monster_id,level,result,hits);
}

void BankTransferTick(Connection *c) {
    BankEvent e;BankRequest *r;
    if(!c||!pending_withdrawal)return;
    if(c->transfer.state!=TRANSFER_COMPLETE&&c->transfer.state!=TRANSFER_FAILED)return;
    r=FindRequest(pending_withdrawal);memset(&e,0,sizeof(e));e.request_id=pending_withdrawal;
    e.type=(r&&c->transfer.state==TRANSFER_COMPLETE)?EV_WITHDRAW_DONE:EV_WITHDRAW_FAILED;
    if(AppendEvent(&e)) {
        if(r)RequestSendMailFmt(c,r->player,
          e.type==EV_WITHDRAW_DONE?"Withdrawal completed":"Withdrawal failed",
          e.type==EV_WITHDRAW_DONE?
          "Request #%u delivered; bank balance debited.":"Request #%u failed; no balance was debited.",r->id);
        pending_withdrawal=0;
    }
}


static int BankJsonAppend(char *dst,size_t cap,size_t *used,const char *fmt,...) {
    va_list ap; int n; if(*used>=cap)return 0;
    va_start(ap,fmt); n=vsnprintf(dst+*used,cap-*used,fmt,ap); va_end(ap);
    if(n<0||(size_t)n>=cap-*used)return 0; *used+=(size_t)n; return 1;
}
static int BankJsonString(char *dst,size_t cap,size_t *used,const char *s) {
    const unsigned char *p=(const unsigned char *)(s?s:"");
    if(!BankJsonAppend(dst,cap,used,"\""))return 0;
    for(;*p;p++){if(*p=='"'||*p=='\\'){if(!BankJsonAppend(dst,cap,used,"\\%c",*p))return 0;}
      else if(*p<0x20){if(!BankJsonAppend(dst,cap,used,"\\u%04x",(unsigned)*p))return 0;}
      else if(!BankJsonAppend(dst,cap,used,"%c",*p))return 0;}
    return BankJsonAppend(dst,cap,used,"\"");
}
static const char *BankStatusName(unsigned s) {
    switch(s){case PENDING:return "pending";case APPROVED:return "approved";case REJECTED:return "rejected";case COMPLETED:return "completed";case FAILED:return "failed";default:return "unknown";}
}
uint64_t BankGetCloudRevision(void){BankInit();return bank_revision;}
int BankAppendCloudJson(char *dst,size_t cap,size_t *used) {
    size_t i; BankInit();
    if(!BankJsonAppend(dst,cap,used,",\"bank_accounts\":["))return 0;
    for(i=0;i<account_count;i++){BankAccount *a=&accounts[i];if(i&&!BankJsonAppend(dst,cap,used,","))return 0;
      if(!BankJsonAppend(dst,cap,used,"{\"game_name\":")||!BankJsonString(dst,cap,used,a->name)||
      !BankJsonAppend(dst,cap,used,",\"food\":\"%" PRIu64 "\",\"stone\":\"%" PRIu64 "\",\"wood\":\"%" PRIu64 "\",\"ore\":\"%" PRIu64 "\",\"gold\":\"%" PRIu64 "\"}",a->balance[0],a->balance[1],a->balance[2],a->balance[3],a->balance[4]))return 0;}
    if(!BankJsonAppend(dst,cap,used,"],\"bank_requests\":["))return 0;
    for(i=0;i<request_count;i++){BankRequest *r=&requests[i];if(i&&!BankJsonAppend(dst,cap,used,","))return 0;
      if(!BankJsonAppend(dst,cap,used,"{\"local_id\":%u,\"client_request_id\":\"wise-seal-%u\",\"game_name\":",r->id,r->id)||
      !BankJsonString(dst,cap,used,r->player)||
      !BankJsonAppend(dst,cap,used,",\"request_type\":\"%s\",\"resource\":\"%s\",\"amount\":\"%" PRIu64 "\",\"status\":\"%s\",\"created_at\":%" PRId64 "}",r->type==DEPOSIT?"deposit":"withdraw",ResourceName(r->resource),r->amount,BankStatusName(r->status),r->created_at))return 0;}
    if(!BankJsonAppend(dst,cap,used,"],\"bank_transactions\":["))return 0;
    for(i=0;i<cloud_transaction_count;i++){CloudBankTransaction *t=&cloud_transactions[i];if(i&&!BankJsonAppend(dst,cap,used,","))return 0;
      if(!BankJsonAppend(dst,cap,used,"{\"client_request_id\":\"wise-seal-%u\",\"idempotency_key\":\"wise-seal-%u-%s\",\"game_name\":",t->request_id,t->request_id,t->type)||
      !BankJsonString(dst,cap,used,t->player)||
      !BankJsonAppend(dst,cap,used,",\"transaction_type\":\"%s\",\"resource\":\"%s\",\"amount_delta\":\"%" PRId64 "\",\"created_at\":%" PRId64 "}",t->type,ResourceName(t->resource),t->delta,t->timestamp))return 0;}
    return BankJsonAppend(dst,cap,used,"]");
}

size_t BankGetCloudHunts(CloudHuntReport *out, size_t capacity)
{
    size_t i, count = 0;
    if (!out || capacity == 0) return 0;
    BankInit();
    for (i = hunt_count; i > 0 && count < capacity; --i) {
        const HuntReport *h = &hunts[i - 1];
        if (!h->serial || !h->monster_id) continue;
        memset(&out[count], 0, sizeof(out[count]));
        out[count].serial = h->serial;
        out[count].monster_id = h->monster_id;
        out[count].level = h->level;
        out[count].result = h->result;
        out[count].hits = h->hits;
        out[count].timestamp = h->timestamp;
        snprintf(out[count].player_name, sizeof(out[count].player_name), "%s", h->player);
        count++;
    }
    return count;
}
