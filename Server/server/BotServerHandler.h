#pragma once

#define _MAX_BOTSERVER							80
#define _MAX_BOTSHOP_ITEMS						8

#define _RICARTEN_XMIN							-306087
#define _RICARTEN_XMAX							227290
#define _RICARTEN_ZMIN							-4717634
#define _RICARTEN_ZMAX							-4227246

enum EBotMode
{
	BOTMODE_IdleRoam	= 0,
	BOTMODE_Shop		= 1,
	BOTMODE_Hunter		= 2,
	BOTMODE_Leaving		= 3,
	BOTMODE_Companion	= 4,
	BOTMODE_AFK			= 5,
};

struct SBotShopItem
{
	BOOL										bValid;
	int											iItemID;
	char										szName[32];
	int											iPrice;
	int											iStock;
};

struct PacketGetUnitInfo : Packet
{
	DWORD									dwObjectID;
	int										iX;
	int										iY;
	int										iZ;
	int										ax,ay,az;
	int										iState;

	struct CharacterData						sCharInfo;
};


struct SBotServer
{
	BOOL										bValid;
	EBotMode									eMode;
	DWORD										dwObjectID;
	DWORD										dwTime;
	int											iPositionItemHandL;
	int											iPositionItemHandR;
	int											iPositionItemHandB;
	int											iPrevX;
	int											iPrevY;
	int											iPrevZ;
	int											iX;
	int											iY;
	int											iZ;
	int											iMapID;
	int											iHomeX;
	int											iHomeY;
	int											iHomeZ;
	int											iTargetX;
	int											iTargetY;
	int											iTargetZ;
	DWORD										dwTargetMonsterID;
	int											iRoamRadius;
	short										sAngleY;
	BOOL										bMoving;
	BOOL										bRunning;
	BOOL										bAttacking;
	short										sAttackSeq;
	BOOL										bAutoAI;
	BOOL										bAutoSpawned;
	DWORD										dwNextMoveTime;
	DWORD										dwNextChatTime;
	DWORD										dwNextAttackTime;
	DWORD										dwAttackAnimUntil;
	DWORD										dwNextShopSignTime;
	DWORD										dwLeaveEndTime;
	DWORD										dwOwnerID;
	DWORD										dwNextHealTime;
	char										szTextSay[128];
	BOOL										bSay;
	char										szShopTitle[128];
	SBotShopItem								saShopItems[_MAX_BOTSHOP_ITEMS];
	CharacterData									sCharInfo;
};

struct PacketBotLogin : Packet
{
	BOOL										bAdd;
	char										szCharName[32];
	DWORD										dwObjectID;
	int											iIndexServer;
};

class CBotServerHandler
{
protected:
	DWORD										dwTimeUpdate = 0;
	DWORD										dwNextAutoPopulateTime = 0;
	BOOL										bAutoWorldEnabled = TRUE;
	BOOL										baMapPopulated[64];
private:
	SBotServer									sBotData[_MAX_BOTSERVER];

	SBotServer									* GetFreeSlot();

	SBotServer									* FindBotByName( const char * pszCharName );

	BOOL										Inside( int iX, int iZ );

	BOOL										HasPlayerInMap( int iMapID );

	void										PopulateWorldForPlayers( DWORD dwNow );

	int											GetZoneRecommendedLevel( int iMapID, int iPlayerLv );

	DWORD										AllocateBotObjectID();

	void										SetupPresetCharacter( SBotServer * psBotData, const char * pszCharName, ECharacterClass eClass, int iLevel );

	void										EquipStarterWeapon( SBotServer * psBotData, ECharacterClass eClass );

	void										SetupDefaultShopItems( SBotServer * psBotData );

	UnitData									* FindNearestMonster( SBotServer * psBotData, int iMaxRange );

	void										UpdateRoamAI( SBotServer * psBotData, DWORD dwNow );

	void										UpdateHunterAI( SBotServer * psBotData, DWORD dwNow );

	void										UpdateShopAI( SBotServer * psBotData, DWORD dwNow );

	void										UpdateLeavingAI( SBotServer * psBotData, DWORD dwNow );

	void										UpdateCompanionAI( SBotServer * psBotData, DWORD dwNow );

	void										SnapBotToGround( SBotServer * psBotData );

	void										SendBotStatusToNearby( SBotServer * psBotData );

public:
	CBotServerHandler();
	virtual ~CBotServerHandler();

	void										AddGameBot( struct PacketBotLogin * psPacket );

	void										OnGetUnitInfo( User * pcUser, struct PacketSimple * psPacket );

	BOOL										CreateBot( const char * pszCharName, int iX, int iY, int iZ );

	BOOL										CreateBotPreset( const char * pszCharName, ECharacterClass eClass, int iLevel, int iX, int iY, int iZ, int iMapID, int iRoamRadius = 9000, EBotMode eMode = BOTMODE_IdleRoam, const char * pszShopTitle = NULL );

	BOOL										ListBotShop( User * pcUser, const char * pszCharName );

	BOOL										BuyFromBotShop( User * pcUser, const char * pszCharName, int iSlot );

	BOOL										JoinBotTeam( User * pcUser, const char * pszCharName );

	BOOL										LeaveBotTeam( User * pcUser, const char * pszCharName );

	void										SetAutoWorldEnabled( BOOL bEnabled );

	BOOL										IsAutoWorldEnabled() const { return bAutoWorldEnabled; }

	int											CleanBotsArea( User * pcUser, int iRadius = 180000 );

	int											DeleteAllBots();

	BOOL										DeleteBot( const char * pszCharName );

	BOOL										IsOnlineBot( const  char * pszCharName );

	BOOL										SetItemHand( int iHand, char * pszCharName, char * pszItemName );
	BOOL										SetBotSay( char * pszCharName, char * pszText );

	void										Tick();

};
