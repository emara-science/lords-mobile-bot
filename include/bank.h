#ifndef SEAL_BANK_H
#define SEAL_BANK_H

#include "connection.h"

void BankInit(void);
void BankHandleCommand(Connection *c, const char *player_name, const char *command);
void BankTransferTick(Connection *c);
void BankHandleResourceReport(Connection *c, uint32_t serial, const char *sender, uint8_t result, const uint32_t resources[5]);
void BankHandleMonsterReport(Connection *c, uint32_t serial, uint32_t monster_id, uint8_t level, uint8_t result, uint8_t hits);

typedef struct {
    uint32_t serial;
    uint32_t monster_id;
    uint8_t level;
    uint8_t result;
    uint16_t hits;
    int64_t timestamp;
    char player_name[14];
} CloudHuntReport;
size_t BankGetCloudHunts(CloudHuntReport *out, size_t capacity);
uint64_t BankGetCloudRevision(void);
int BankAppendCloudJson(char *dst, size_t capacity, size_t *used);

#endif
