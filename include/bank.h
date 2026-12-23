#ifndef SEAL_BANK_H
#define SEAL_BANK_H

#include "connection.h"

void BankInit(void);
void BankHandleCommand(Connection *c, const char *player_name, const char *command);
void BankTransferTick(Connection *c);

#endif
