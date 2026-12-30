#pragma once

#define _MAX_BOTSERVER							220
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

enum EBotGearTier
{
	BOTGEAR_Low			= 0,
	BOTGEAR_Medium		= 1,
	BOTGEAR_High		= 2,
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
	BOOL										bPermanent;
	BOOL										bWasNearPlayer;
	BOOL										bWasNearDialog;
	DWORD										dwNextDialogTime;
	DWORD										dwNextLevelSyncTime;
	DWORD										dwAttackTargetSerial;
	int											iGearTier;
	int											iHomeMapID;
	char										szTitle[25];
	short										sTitleRarity;
	short										sPlayerAuraId;
	DWORD										dwNextEffectSyncTime;
	DWORD										dwNextMoveTime;
	DWORD										dwNextChatTime;
	DWORD										dwNextAttackTime;
	DWORD										dwAttackAnimUntil;
	DWORD										dwNextShopSignTime;
	DWORD										dwLeaveEndTime;
	DWORD										dwOwnerID;
	DWORD										dwNextHealTime;
	DWORD										dwLastMoveTick;
	DWORD										dwNextSkillTime;
	DWORD										dwSkillAnimUntil;
	short										sActiveSkillCode;
	int											iGroupID;
	int											iGroupSlot;
	DWORD										dwLastNetSyncTime;
	DWORD										dwApproachInviteUserID;
	DWORD										dwApproachEndTime;
	DWORD										dwInvitedUserID;
	DWORD										dwInviteExpireTime;
	DWORD										dwNextInviteCheckTime;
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
	int											iNextGroupID = 1;
	DWORD										dwNextPartyInviteGlobal = 0;
	DWORD										dwNextPartyDataSync = 0;
	int											iBotPartyMode = PARTYMODE_Normal;
	int											iDefaultGearTier = BOTGEAR_Medium;
	DWORD										dwNextNearRevealTime = 0;
	int											iPendingTownMapID = -1;
	int											iPendingTownIdx = 0;
	int											iPendingTownLimit = 0;
	int											iPendingTownX = 0;
	int											iPendingTownY = 0;
	int											iPendingTownZ = 0;
	int											iPendingTownBaseLv = 0;
	int											iPendingTownShopIdx = 0;
	DWORD										dwNextTownSpawnTick = 0;
	BOOL										baPriestessSpawned[72];
private:
	SBotServer									sBotData[_MAX_BOTSERVER];

	SBotServer									* GetFreeSlot();

	SBotServer									* FindBotByName( const char * pszCharName );

	BOOL										Inside( int iX, int iZ ) const;

	BOOL										IsTownMap( int iMapID ) const;

	BOOL										HasPlayerInMap( int iMapID );

	int											CountBotsInMap( int iMapID, BOOL bExcludeCompanions = TRUE );

	BOOL										IsValidMapPosition( int iMapID, int iX, int iY, int iZ ) const;

	BOOL										FindWalkableSpot( int iMapID, int iOriginX, int iOriginY, int iOriginZ, int iTargetX, int iTargetZ, int & outX, int & outY, int & outZ, int iMaxHeightDiff = 0x2000 ) const;

	BOOL										FindWalkableDistrictSpot( int iMapID, int iRefY, int iAnchorX, int iAnchorZ, int & outX, int & outY, int & outZ ) const;

	BOOL										HasPendingInviteForUser( DWORD dwUserID, DWORD dwNow ) const;

	void										PopulateWorldForPlayers( DWORD dwNow );

	int											GetZoneRecommendedLevel( int iMapID, int iPlayerLv );

	DWORD										AllocateBotObjectID();

	void										SetupPresetCharacter( SBotServer * psBotData, const char * pszCharName, ECharacterClass eClass, int iLevel );

	void										ApplyBotStatsAndModel( SBotServer * psBotData );

	void										ApplyBotLevelAndRank( SBotServer * psBotData, int iLevel, BOOL bReequipGear = TRUE, BOOL bBroadcast = TRUE );

	void										EquipBotGear( SBotServer * psBotData, EBotGearTier eTier );

	void										EquipStarterWeapon( SBotServer * psBotData, ECharacterClass eClass );

	void										BroadcastBotUnitInfo( SBotServer * psBotData );

	void										SanitizeBotTitle( SBotServer * psBotData );

	void										UpdatePermanentPriestessProximity( SBotServer * psBotData, DWORD dwNow );

	void										SetupDefaultShopItems( SBotServer * psBotData, int iShopPreset = 0 );

	UnitData									* FindNearestMonster( SBotServer * psBotData, int iMaxRange );

	int											CountCompanionsForOwner( DWORD dwOwnerID );

	int											GetMoveStep( SBotServer * psBotData, DWORD dwDeltaMs, BOOL bRunning );

	short										PickClassSkill( ECharacterClass eClass, int iLevel, BOOL bHealing );

	void										TryHealSelfOrParty( SBotServer * psBotData, DWORD dwNow );

	BOOL										UpdateApproachInviteAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs );

	void										TryInviteNearbyPlayer( SBotServer * psBotData, DWORD dwNow );

	void										SendPartyUpdateToOwner( User * pcUser );

	void										SendPartyDataToOwner( User * pcUser );

	void										SyncAllBotParties( DWORD dwNow );

	void										ReindexOwnerCompanions( DWORD dwOwnerID );

	void										UpdateRoamAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs );

	void										UpdateHunterAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs );

	void										UpdateShopAI( SBotServer * psBotData, DWORD dwNow );

	void										UpdateLeavingAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs );

	void										UpdateCompanionAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs );

	void										SnapBotToGround( SBotServer * psBotData );

	BOOL										FindWalkableRawSpot( int iMapID, int iRefY, int iAnchorX, int iAnchorZ, int & outX, int & outY, int & outZ, int iMaxHeightDiff = 0x7000 ) const;

	BOOL										HasPermanentPriestessNear( int iMapID, int iX, int iZ, double dRadius ) const;

	int											CountPermanentPriestessesInMap( int iMapID ) const;

	void										SpawnPermanentPriestess( int iMapID, int iX, int iY, int iZ, int iLevel, const char * pszBaseName );

	void										EnsurePermanentPriestessesForMap( int iMapID, int iPlayerX, int iPlayerY, int iPlayerZ, int iBaseLv );

	void										ProcessPendingTownSpawns( DWORD dwNow );

	void										ReturnBotHome( SBotServer * psBotData );

	void										SendBotEffectToPlayer( User * pcUser, SBotServer * psBotData );

	void										SendBotStatusToNearby( SBotServer * psBotData, DWORD dwNow );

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

	BOOL										AcceptBotInvite( User * pcUser );

	BOOL										DeclineBotInvite( User * pcUser );

	BOOL										HandleNativePartyJoin( User * pcUser, int iBotObjectID );

	BOOL										HandleNativePartyAccept( User * pcUser, struct PacketRequestParty * psPacket );

	BOOL										HandleNativePartyInviteBot( User * pcUser, struct PacketRequestParty * psPacket );

	BOOL										HandleNativePartyAction( User * pcUser, struct PacketActionParty * psPacket );

	int											AllocateGroupID() { return iNextGroupID++; }

	void										AssignSquadGroup( int iGroupID, const char * pszLeader, const char * pszMember1, const char * pszMember2 );

	void										SetAutoWorldEnabled( BOOL bEnabled );

	BOOL										IsAutoWorldEnabled() const { return bAutoWorldEnabled; }

	int											CleanBotsArea( User * pcUser, int iRadius = 180000 );

	int											DeleteAllBots();

	BOOL										DeleteBot( const char * pszCharName );

	BOOL										IsOnlineBot( const  char * pszCharName );

	BOOL										SetItemHand( int iHand, char * pszCharName, char * pszItemName );
	BOOL										SetBotSay( char * pszCharName, char * pszText );

	BOOL										SetBotGear( User * pcUser, const char * pszTier, const char * pszTarget = NULL );

	EBotGearTier								GetDefaultGearTier() const { return (EBotGearTier)iDefaultGearTier; }

	void										Tick();

};
