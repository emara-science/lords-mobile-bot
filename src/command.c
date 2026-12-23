#include "command.h"
#include <ctype.h>
#include "items.h"
#include "protocol.h"
#include "bank.h"

/*
 * NOTE:
 *
 * This module is currently a work in progress.
 * The implementation is functional but not considered final.
 * Additional optimizations, structural improvements, and new features
 * are expected as the project continues to evolve.
 */
 
/*
void format_number2(uint64_t num, char *out, size_t size) {
    if (num >= 1000000000ULL) {
    	snprintf(out, size, "%.*fB", 2, num / 1000000000.0);
        // snprintf(out, size, "%lluB", num / 1000000000ULL);
    } else if (num >= 1000000ULL) {
    	snprintf(out, size, "%.*fM", 2, num / 1000000.0);
        // snprintf(out, size, "%lluM", num / 1000000ULL);
    } else if (num >= 1000ULL) {
    	snprintf(out, size, "%.*fK", 2, num / 1000.0);
        // snprintf(out, size, "%lluK", num / 1000ULL);
    } else {
        snprintf(out, size, "%lu", num);
    }
}*/

void ShowBankBalance(Connection *c, const char *player_name);


static bool PlayerNameEqual(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return false;
    while (*a != '\\0' && *b != '\\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\\0' && *b == '\\0';
}

static bool IsAdmin(const Connection *c, const char *player_name)
{
    return c != NULL && player_name != NULL &&
           c->bot.admin_name[0] != '\0' &&
           PlayerNameEqual(player_name, c->bot.admin_name);
}

static bool RequireAdmin(Connection *c, const char *player_name)
{
    if (IsAdmin(c, player_name))
        return true;

    if (c != NULL && player_name != NULL)
        RequestSendMail(c, player_name, "Unauthorized",
                        "This command is restricted to the configured administrator.");
    return false;
}

void SuperUserAccess(Connection *c,
                     const char *player_name,
                     const char *new_admin)
{
    size_t new_admin_length;

    if (!RequireAdmin(c, player_name))
        return;

    if (new_admin == NULL || new_admin[0] == '\0') {
        RequestSendMail(c, player_name, "Invalid administrator",
                        "Provide a valid player name (maximum 12 characters).");
        return;
    }

    new_admin_length = strlen(new_admin);
    if (new_admin_length >= sizeof(c->bot.admin_name) ||
        strpbrk(new_admin, " \t\r\n") != NULL) {
        RequestSendMail(c, player_name, "Invalid administrator",
                        "The administrator name must be 1-12 characters with no spaces.");
        return;
    }

    memcpy(c->bot.admin_name, new_admin, new_admin_length + 1);
    RequestSendMailFmt(c, player_name, "Admin Updated",
                       "%s is now the system administrator.",
                       c->bot.admin_name);
}
void command_handler(Connection *c, const char *player_name, const char *message)
{
    if (c == NULL || player_name == NULL || message == NULL ||
        c->bot.command_prefix == 0 || message[0] == '\0')
        return;

    if (message[0] != c->bot.command_prefix)
        return;

    ++message; /* Skip command prefix. */

    if ((strncmp(message, "bank", 4) == 0 && (message[4] == '\0' || message[4] == ' ')) ||
        (strncmp(message, "hunt", 4) == 0 && (message[4] == '\0' || message[4] == ' '))) {
        BankHandleCommand(c, player_name, message);
        return;
    }

    if (strncmp(message, "food", 4) == 0 &&
        (message[4] == '\0' || message[4] == ' ')) {
        if (RequireAdmin(c, player_name))
            ResourceCommandHandler(c, player_name, message + 4, RESOURCE_FOOD, "food");
        return;
    }

    if (strncmp(message, "stone", 5) == 0 &&
        (message[5] == '\0' || message[5] == ' ')) {
        if (RequireAdmin(c, player_name))
            ResourceCommandHandler(c, player_name, message + 5, RESOURCE_ROCK, "stone");
        return;
    }

    if (strncmp(message, "wood", 4) == 0 &&
        (message[4] == '\0' || message[4] == ' ')) {
        if (RequireAdmin(c, player_name))
            ResourceCommandHandler(c, player_name, message + 4, RESOURCE_WOOD, "wood");
        return;
    }

    if (strncmp(message, "ore", 3) == 0 &&
        (message[3] == '\0' || message[3] == ' ')) {
        if (RequireAdmin(c, player_name))
            ResourceCommandHandler(c, player_name, message + 3, RESOURCE_ORE, "ore");
        return;
    }

    if (strncmp(message, "gold", 4) == 0 &&
        (message[4] == '\0' || message[4] == ' ')) {
        if (RequireAdmin(c, player_name))
            ResourceCommandHandler(c, player_name, message + 4, RESOURCE_GOLD, "gold");
        return;
    }

    if (strncmp(message, "bank bal", 8) == 0 &&
        (message[8] == '\0' || message[8] == ' ')) {
        if (RequireAdmin(c, player_name))
            ShowBankBalance(c, player_name);
        return;
    }

    if (strncmp(message, "su", 2) == 0) {
        if (message[2] == '\0') {
            RequestSendMailFmt(c, player_name, "Sudo access",
                               "Usage: %csu PLAYER_NAME",
                               c->bot.command_prefix);
            return;
        }

        if (message[2] == ' ') {
            SuperUserAccess(c, player_name, message + 3);
            return;
        }
    }
}
uint64_t parse_number_u64(const char *str) {
    double value = 0.0;
    char suffix = '\0';

    // Read numeric part and optional suffix
    sscanf(str, "%lf%c", &value, &suffix);
    suffix = tolower(suffix); // handle both lowercase and uppercase

    // Apply multiplier
    switch (suffix) {
        case 'k': value *= 1000ULL; break;
        case 'm': value *= 1000000ULL; break;
        case 'b': value *= 1000000000ULL; break;
        default: break;//return 0;//break; // no suffix
    }

    if (value < 0) value = 0;

    return (uint64_t)value;
}


static void ResourceCommandHandler(
    Connection *c,
    const char *player_name,
    const char *message,
    ResourceType type,
    const char *name
)
{
    size_t player_name_length;

    if (!RequireAdmin(c, player_name))
        return;

    if (player_name == NULL)
        return;

    player_name_length = strlen(player_name);
    if (player_name_length == 0 ||
        player_name_length >= sizeof(c->transfer.target_name)) {
        RequestSendMail(c, player_name, "Invalid player name",
                        "The player name is too long for a resource transfer.");
        return;
    }

	if (c->transfer.state != TRANSFER_IDLE) {
		// Same player -> replace current pending request 
		if (PlayerNameEqual(c->transfer.target_name, player_name)) {
			memset(&c->transfer, 0, sizeof(c->transfer));
			c->transfer.state = TRANSFER_IDLE;
			// Continue below and assign the new request 
		} else {
			// Different player -> reject
			RequestSendMailFmt(
				c,
				player_name,
				"Transfer Busy",
				"Currently sending resources to %s. Use %cstop to cancel.",
				c->transfer.target_name,
				c->bot.command_prefix
			);
			
			return;
		}
	}
	
	char amount_str[32] = {0};
	
	if (sscanf(message, "%31s", amount_str) != 1)
		return;
	
	uint64_t amount = parse_number_u64(amount_str);
	
	if (amount == 0 || amount > UINT32_MAX)
		return;
	
	uint32_t current = 0;
	uint32_t reserve = 0;
	
	switch (type) {
		case RESOURCE_FOOD:
			current = c->resources.food;
			reserve = c->bank.reserve.food;
			break;
		case RESOURCE_ROCK:
			current = c->resources.rock;
			reserve = c->bank.reserve.rock;
			break;
		case RESOURCE_WOOD:
			current = c->resources.wood;
			reserve = c->bank.reserve.wood;
			break;
		case RESOURCE_ORE:
			current = c->resources.ore;
			reserve = c->bank.reserve.ore;
			break;
		case RESOURCE_GOLD:
			current = c->resources.gold;
			reserve = c->bank.reserve.gold;
			break;
	}
	
	if (current <= reserve || amount > (current - reserve)) {
		char curr_amount_str[20];
		
		format_number2(current > reserve ? current - reserve : 0, curr_amount_str, sizeof(curr_amount_str));
		
		RequestSendMailFmt(
			c,
			player_name,
			"Not Enough Resources",
			"Only %s %s available.",
			curr_amount_str,
			name
		);
		return;
	}
	
	c->transfer.amount = (uint32_t)amount;
	c->transfer.remaining = (uint32_t)amount;
	c->transfer.resource_type = type;
	
	memcpy(c->transfer.target_name, player_name, player_name_length + 1);
	
	c->transfer.state = TRANSFER_FIND_TARGET;
}



uint64_t GetBagFood(Connection *c) {
	return 
		((uint64_t)c->items[FOOD_5K].quantity * 5000) + // FOOD 5K
		((uint64_t)c->items[FOOD_30K].quantity * 30000) + // FOOD 30K
		((uint64_t)c->items[FOOD_150K].quantity * 150000) + // FOOD 150K
		((uint64_t)c->items[FOOD_500K].quantity * 500000) + // FOOD 500K
		((uint64_t)c->items[FOOD_2M].quantity * 2000000) + // FOOD 2M
		((uint64_t)c->items[FOOD_6M].quantity * 6000000) + // FOOD 6M
		((uint64_t)c->items[FOOD_20M].quantity * 20000000) + // FOOD 20M
		((uint64_t)c->items[FOOD_60M].quantity * 60000000); // FOOD 60M
}


uint64_t GetBagRock(Connection *c) {
	return 
		((uint64_t)c->items[STONE_3K].quantity   * 3000) + // STONE 3K
		((uint64_t)c->items[STONE_10K].quantity  * 10000) + // STONE 10K
		((uint64_t)c->items[STONE_50K].quantity  * 50000) + // STONE 50K
		((uint64_t)c->items[STONE_150K].quantity * 150000) + // STONE 150K
		((uint64_t)c->items[STONE_500K].quantity * 500000) + // STONE 500K
		((uint64_t)c->items[STONE_1_5M].quantity * 1500000) + // STONE 1.5M
		((uint64_t)c->items[STONE_5M].quantity   * 5000000) + // STONE 5M
		((uint64_t)c->items[STONE_15M].quantity  * 15000000); // STONE 15M
}


uint64_t GetBagWood(Connection *c) {
	return 
		((uint64_t)c->items[TIMBER_3K].quantity * 3000) + // WOOD 3K
		((uint64_t)c->items[TIMBER_10K].quantity * 10000) + // WOOD 10K
		((uint64_t)c->items[TIMBER_50K].quantity * 50000) + // WOOD 50K
		((uint64_t)c->items[TIMBER_150K].quantity * 150000) + // WOOD 150K
		((uint64_t)c->items[TIMBER_500K].quantity * 500000) + // WOOD 500K
		((uint64_t)c->items[TIMBER_1_5M].quantity * 1500000) + // WOOD 1.5M
		((uint64_t)c->items[TIMBER_5M].quantity * 5000000) + // WOOD 5M
		((uint64_t)c->items[TIMBER_15M].quantity * 15000000); // WOOD 15M
}

uint64_t GetBagOre(Connection *c) {
	return 
		((uint64_t)c->items[ORE_3K].quantity * 3000) + // ORE 3K
		((uint64_t)c->items[ORE_10K].quantity * 10000) + // ORE 10K
		((uint64_t)c->items[ORE_50K].quantity * 50000) + // ORE 50K
		((uint64_t)c->items[ORE_150K].quantity * 150000) + // ORE 150K
		((uint64_t)c->items[ORE_500K].quantity * 500000) + // ORE 500K
		((uint64_t)c->items[ORE_1_5M].quantity * 1500000) + // ORE 1.5M
		((uint64_t)c->items[ORE_5M].quantity * 5000000) + // ORE 5M
		((uint64_t)c->items[ORE_15M].quantity * 15000000); // ORE 15M
}

uint64_t GetBagGold(Connection *c) {
	return 
		((uint64_t)c->items[GOLD_3K].quantity   * 3000) + // FOOD 5K
		((uint64_t)c->items[GOLD_15K].quantity  * 15000) + // FOOD 30K
		((uint64_t)c->items[GOLD_50K].quantity  * 50000) + // FOOD 150K
		((uint64_t)c->items[GOLD_200K].quantity * 200000) + // FOOD 500K
		((uint64_t)c->items[GOLD_600K].quantity * 600000) + // FOOD 2M
		((uint64_t)c->items[GOLD_2M].quantity   * 2000000) + // FOOD 6M
		((uint64_t)c->items[GOLD_6M].quantity   * 6000000); // FOOD 20M
}


void ShowBankBalance(Connection *c, const char *player_name) {
	if (!PlayerNameEqual(c->bot.admin_name, player_name)) {
		// Return message if necessary 
		RequestSendMail(c, player_name, "Unauthorize", "You don't have permission to see bank balance!.");
		return;
	}
	
	if (!c->items_loaded) {
		RequestSendMail(c, player_name, "Problem encounter", "Something went wrong please try again later.");
		return;
	}
	
	
	char bank_food[20];
	char bank_rock[20];
	char bank_wood[20];
	char bank_ore [20];
	char bank_gold[20];
	
	char bag_food[20];
	char bag_rock[20];
	char bag_wood[20];
	char bag_ore [20];
	char bag_gold[20];
	
	char sum_food[20];
	char sum_rock[20];
	char sum_wood[20];
	char sum_ore [20];
	char sum_gold[20];
	
	
	// Format BANK
	format_number2(c->resources.food, bank_food, sizeof(bank_food));
	format_number2(c->resources.rock, bank_rock, sizeof(bank_rock));
	format_number2(c->resources.wood, bank_wood, sizeof(bank_wood));
	format_number2(c->resources.ore,  bank_ore,  sizeof(bank_ore));
	format_number2(c->resources.gold, bank_gold, sizeof(bank_gold));
	
	uint64_t BagFood = GetBagFood(c);
	uint64_t BagRock = GetBagRock(c);
	uint64_t BagWood = GetBagWood(c);
	uint64_t BagOre = GetBagOre(c);
	uint64_t BagGold= GetBagGold(c);
	
	// Format BAG
	format_number2(BagFood, bag_food, sizeof(bag_food));
	format_number2(BagRock, bag_rock, sizeof(bag_rock));
	format_number2(BagWood, bag_wood, sizeof(bag_wood));
	format_number2(BagOre,  bag_ore,  sizeof(bag_ore));
	format_number2(BagGold, bag_gold, sizeof(bag_gold));
		
	// Format TOTAL
	format_number2(c->resources.food + BagFood,  sum_food, sizeof(sum_food));
	format_number2(c->resources.rock + BagRock,  sum_rock, sizeof(sum_rock));
	format_number2(c->resources.wood + BagWood,  sum_wood, sizeof(sum_wood));
	format_number2(c->resources.ore  + BagOre,   sum_ore,  sizeof(sum_ore));
	format_number2(c->resources.gold + BagGold,  sum_gold, sizeof(sum_gold));
	
	RequestSendMailFmt(c, player_name, "Bank Balance", 
		"[BNK] Food: %s | Stone: %s | Wood: %s | Ore: %s | Gold: %s\n"
		"[BAG] Food: %s | Stone: %s | Wood: %s | Ore: %s | Gold: %s\n"
		"[SUM] Food: %s | Stone: %s | Wood: %s | Ore: %s | Gold: %s",
		bank_food, bank_rock, bank_wood, bank_ore, bank_gold,
		bag_food, bag_rock, bag_wood, bag_ore, bag_gold,
		sum_food, sum_rock, sum_wood, sum_ore, sum_gold
	);
	return;
}