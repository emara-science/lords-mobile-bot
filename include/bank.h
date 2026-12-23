#ifndef SEAL_BANK_H
#define SEAL_BANK_H

#include "connection.h"

void BankInit(void);
void BankHandleCommand(Connection *c, const char *player_name, const char *command);
void BankTransferTick(Connection *c);\nvoid BankHandleResourceReport(Connection *c, uint32_t serial, const char *sender, uint8_t result, const uint32_t resources[5]);\nvoid BankHandleMonsterReport(Connection *c, uint32_t serial, uint32_t monster_id, uint8_t level, uint8_t result, uint8_t hits);

#endif
