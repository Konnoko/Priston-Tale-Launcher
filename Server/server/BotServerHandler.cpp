#include "stdafx.h"
#include "BotServerHandler.h"
#include <cmath>

extern ItemData * pAllocItemTable;
extern UINT iTableItemCompressPosition;

namespace
{
	static const char * k_aszBotChatLines[] =
	{
		"Busco party para levelear!",
		"Alguien vende botas buenas?",
		"Buen dia, esta linda la ciudad hoy!",
		"Suerte con los drops!",
		"Vamos a Navisko en un rato?",
		"Compro jera y sheltoms!",
		"Alguien vende force barato?",
		"Cambio Celesto por Devine!",
		"A quien le pinta hunting?"
	};

	static const int k_iBotChatLineCount = (int)(sizeof( k_aszBotChatLines ) / sizeof( k_aszBotChatLines[0] ));

	static short ComputePTAngle( int iDeltaX, int iDeltaZ )
	{
		double dAngleRad = std::atan2( (double)iDeltaX, (double)iDeltaZ );
		int iAnglePT = (int)(dAngleRad * (2048.0 / 3.14159265358979323846));
		return (short)(iAnglePT & 4095);
	}

	static BOOL IsRangedClass( ECharacterClass eClass )
	{
		return (eClass == CHARACTERCLASS_Archer ||
				eClass == CHARACTERCLASS_Magician ||
				eClass == CHARACTERCLASS_Priestess ||
				eClass == CHARACTERCLASS_Atalanta ||
				eClass == CHARACTERCLASS_Shaman);
	}
}


namespace
{
	struct STownBotSpec
	{
		const char * pszName;
		ECharacterClass eClass;
		int iMode; // 0 = Roam, 1 = Shop, 2 = AFK
		int iLv;
		int iDistrict;
		int iOX;
		int iOZ;
		int iRadius;
		const char * pszTitle;
		int iPreset;
	};

	static const STownBotSpec k_asRicartenBots[] =
	{
		// Dist 0 - Entrada del jugador (vida inmediata)
		{ "Neo",    CHARACTERCLASS_Fighter,     0, 35, 0,  18000,  12000, 65000, NULL, 0 },
		{ "Lyra",   CHARACTERCLASS_Archer,      0, 42, 0, -18000,  14000, 68000, NULL, 0 },
		{ "Mila",   CHARACTERCLASS_Priestess,   1, 45, 0,  22000,  -6000,     0, "Vendo Jera / Sheltoms!",   0 },
		{ "Nora",   CHARACTERCLASS_Assassin,    1, 60, 0, -22000,  -8000,     0, "Forces y Cores baratos!",  1 },
		{ "Dante",  CHARACTERCLASS_Knight,      2, 70, 0,  12000, -22000,     0, NULL, 0 },
		// Dist 1 - Plaza central Ricarten
		{ "Zed",    CHARACTERCLASS_Pikeman,     0, 50, 1,  20000,  18000, 75000, NULL, 0 },
		{ "Kira",   CHARACTERCLASS_Atalanta,    0, 48, 1, -22000,  16000, 70000, NULL, 0 },
		{ "Lina",   CHARACTERCLASS_Archer,      1, 38, 1,  24000, -12000,     0, "Sheltoms low y Nied!",     2 },
		{ "Vito",   CHARACTERCLASS_Knight,      1, 52, 1, -24000, -10000,     0, "Might Potions todas!",     3 },
		{ "Faye",   CHARACTERCLASS_Shaman,      2, 64, 1,   8000,  28000,     0, NULL, 0 },
		// Dist 2 - Mercado Oeste
		{ "Taro",   CHARACTERCLASS_Magician,    0, 55, 2,  16000,  14000, 65000, NULL, 0 },
		{ "Sora",   CHARACTERCLASS_Mechanician, 0, 44, 2, -16000, -16000, 65000, NULL, 0 },
		{ "Gina",   CHARACTERCLASS_Priestess,   1, 62, 2,  20000, -14000,     0, "Jera, Devine y Celesto!",  0 },
		{ "Rico",   CHARACTERCLASS_Fighter,     1, 49, 2, -18000,  16000,     0, "Cores de viaje baratos!",  1 },
		// Dist 3 - Plaza Este
		{ "Ivan",   CHARACTERCLASS_Knight,      0, 58, 3,  18000, -14000, 70000, NULL, 0 },
		{ "Iris",   CHARACTERCLASS_Archer,      0, 39, 3, -16000,  18000, 65000, NULL, 0 },
		{ "Nico",   CHARACTERCLASS_Assassin,    1, 66, 3,  22000,  12000,     0, "Might Potions y Force!",   3 },
		{ "Alba",   CHARACTERCLASS_Atalanta,    1, 51, 3, -20000, -12000,     0, "Lucidy, Sereno y Nied!",   2 },
		// Dist 4 - Zona Norte
		{ "Beto",   CHARACTERCLASS_Pikeman,     0, 46, 4,  16000,  16000, 70000, NULL, 0 },
		{ "Lulu",   CHARACTERCLASS_Magician,    0, 53, 4, -18000, -12000, 65000, NULL, 0 },
		{ "Omar",   CHARACTERCLASS_Mechanician, 1, 61, 4,  20000, -10000,     0, "Mirage y Inferna Forces!", 1 },
		{ "Sara",   CHARACTERCLASS_Priestess,   2, 47, 4, -12000,  22000,     0, NULL, 0 },
		// Dist 5 - Zona Sur
		{ "Hugo",   CHARACTERCLASS_Fighter,     0, 54, 5,  14000, -18000, 70000, NULL, 0 },
		{ "Maya",   CHARACTERCLASS_Shaman,      0, 41, 5, -16000,  14000, 65000, NULL, 0 },
		{ "Pato",   CHARACTERCLASS_Knight,      1, 68, 5,  20000,  14000,     0, "Oredo, Bellum y Jera!",    0 },
		{ "Eva",    CHARACTERCLASS_Archer,      2, 57, 5, -20000, -16000,     0, NULL, 0 },
	};

	// Real town/exit/TP anchor coordinates from MapGame.cpp (unshifted, multiplied by 256 at runtime)
	struct SPriestessAnchor
	{
		int iMapID;
		int iX;
		int iZ;
		BOOL bAlreadyShifted;
		const char * pszName;
	};

	static const SPriestessAnchor k_asPriestessAnchors[] =
	{
		// Towns
		{ MAPID_RicartenTown,         -51993, -4493732, TRUE,  "Aurelia" },
		{ MAPID_RicartenTown,            734,   -20119, FALSE, "Lumia"   },
		{ MAPID_PillaiTown,             2245,    78259, FALSE, "Solis"   },
		{ MAPID_PillaiTown,             2000,    72907, FALSE, "Vesta"   },
		{ MAPID_NaviskoTown,           21936,    -1833, FALSE, "Ignia"   },
		{ MAPID_NaviskoTown,           27110,     -479, FALSE, "Pyra"    },
		{ MAPID_NaviskoTown,           21840,     1062, FALSE, "Ember"   },
		{ MAPID_Eura,                  30407,    22232, FALSE, "Cinder"  },
		{ MAPID_Eura,                  31848,    27225, FALSE, "Fiora"   },
		{ MAPID_Atlantis,             -37725,   -17198, FALSE, "Aurelia" },
		{ MAPID_BattleTown,           -23793,    19419, FALSE, "Lyris"   },
		{ MAPID_BattleTown,           -25680,    20862, FALSE, "Seren"   },
		// Combat zone TPs & exits
		{ MAPID_AcasiaForest,         -16638,    -6737, FALSE, "Pyra"    },
		{ MAPID_AcasiaForest,          -8508,   -10576, FALSE, "Ignia"   },
		{ MAPID_BambooForest,          -3408,   -12447, FALSE, "Ember"   },
		{ MAPID_BambooForest,           -292,    -9548, FALSE, "Solis"   },
		{ MAPID_GardenOfFreedom,        2275,   -14828, FALSE, "Lumia"   },
		{ MAPID_GardenOfFreedom,        4844,    -6835, FALSE, "Vesta"   },
		{ MAPID_RefugeOfTheAncients,     410,     4902, FALSE, "Fiora"   },
		{ MAPID_CastleOfTheLost,        3051,    16124, FALSE, "Seren"   },
		{ MAPID_RuinenVillage,          4428,    22511, FALSE, "Aurelia" },
		{ MAPID_RuinenVillage,         10019,    18031, FALSE, "Cinder"  },
		{ MAPID_CursedLand,            16809,    15407, FALSE, "Ignia"   },
		{ MAPID_CursedLand,            13319,     7102, FALSE, "Lyris"   },
		{ MAPID_ForgottenLand,         13466,    -5953, FALSE, "Pyra"    },
		{ MAPID_ForgottenLand,         20041,     -892, FALSE, "Solis"   },
		{ MAPID_Oasis,                 15887,   -11161, FALSE, "Ember"   },
		{ MAPID_AncientsBattlefield,   36128,    -2162, FALSE, "Vesta"   },
		{ MAPID_AncientsBattlefield,   34372,     4277, FALSE, "Lumia"   },
		{ MAPID_ForbiddenLand,         33979,     6080, FALSE, "Fiora"   },
		{ MAPID_ForbiddenLand,         44545,    13063, FALSE, "Seren"   },
		{ MAPID_ForestOfSpirits,       -2949,    40442, FALSE, "Cinder"  },
		{ MAPID_LandOfDusk,            -4730,    48107, FALSE, "Aurelia" },
		{ MAPID_LandOfDusk,            -2349,    49830, FALSE, "Ignia"   },
		{ MAPID_ValleyOfTranquility,     667,    59371, FALSE, "Lyris"   },
		{ MAPID_RoadToTheWind,          1962,    71184, FALSE, "Solis"   },
		{ MAPID_RailwayOfChaos,        45316,    21407, FALSE, "Pyra"    },
		{ MAPID_HeartOfPerum,          33618,    24011, FALSE, "Ember"   },
		{ MAPID_GallubiaValley,        35433,    31892, FALSE, "Vesta"   },
		{ MAPID_GallubiaValley,        34596,    39050, FALSE, "Lumia"   },
		{ MAPID_FrozenSanctuary,       37981,    50790, FALSE, "Fiora"   },
		{ MAPID_LandOfChaos,          -12610,    -1349, FALSE, "Seren"   },
		{ MAPID_LandOfChaos,          -14206,    -1793, FALSE, "Aurelia" },
		{ MAPID_LostTemple,           -12275,    11385, FALSE, "Cinder"  },
		{ MAPID_EndlessTowerF1,        14242,   -40988, FALSE, "Ignia"   },
		{ MAPID_EndlessTowerF2,         5253,   -37708, FALSE, "Lyris"   },
		{ MAPID_IceMineF1,             17862,   -31551, FALSE, "Pyra"    },
		{ MAPID_MysteryForest1,       -37725,   -14828, FALSE, "Solis"   },
		{ MAPID_MysteryForest2,       -44356,   -10738, FALSE, "Ember"   },
		{ MAPID_MysteryForest3,       -48508,   -10576, FALSE, "Vesta"   },
		{ MAPID_MysteryDesert1,       -36252,      -95, FALSE, "Lumia"   },
		{ MAPID_MysteryDesert2,       -32225,     4508, FALSE, "Fiora"   },
		{ MAPID_MysteryDesert3,       -32203,    15803, FALSE, "Seren"   },
	};

	static const char * k_pszEternalFlameTitle = "Bearer of Eternal Flame";

	static const char * k_aszBearerDialogLines[] =
	{
		"The Eternal Flame burns softly... will you carry it with me?",
		"Traveler, a Priestess's light shines brightest beside a brave ally.",
		"Care to walk together? My prayers and wand are yours.",
		"Monsters grow restless nearby. Invite me to your party if you need healing.",
		"I have been waiting here by the Flame for someone courageous.",
		"May the sacred light guide your blade. Need a healer at your side?",
		"Even the brightest ember fades alone. Shall we travel together?",
		"Invite me whenever you are ready - I will watch over your spirit and health.",
		"The wind carries whispers of danger. Let us face it together.",
		"Still resting? Say the word and the Eternal Flame joins your path.",
		"My healing grace is ready whenever you call upon me, adventurer.",
		"A quiet moment before the storm... invite me to your party anytime."
	};

	static const int k_iBearerDialogLineCount = (int)(sizeof( k_aszBearerDialogLines ) / sizeof( k_aszBearerDialogLines[0] ));

	static BOOL IsEternalFlameTitle( const char * pszTitle )
	{
		return (pszTitle && STRINGCOMPAREI( pszTitle, k_pszEternalFlameTitle ));
	}

	static ECharacterRank GetRankForLevel( int iLevel )
	{
		if ( iLevel >= 80 ) return CHARACTERRANK_Rank5;
		if ( iLevel >= 60 ) return CHARACTERRANK_Rank4;
		if ( iLevel >= 40 ) return CHARACTERRANK_Rank3;
		if ( iLevel >= 20 ) return CHARACTERRANK_Rank2;
		return CHARACTERRANK_Rank1;
	}

	static const char * GetGearTierName( EBotGearTier eTier )
	{
		switch ( eTier )
		{
			case BOTGEAR_Low:  return "Low";
			case BOTGEAR_High: return "High";
			default:           return "Medium";
		}
	}

	static const char * GetClassBodyPrefix( ECharacterClass eClass )
	{
		switch ( eClass )
		{
			case CHARACTERCLASS_Fighter:     return "Cb";
			case CHARACTERCLASS_Mechanician: return "Ca";
			case CHARACTERCLASS_Archer:      return "Cd";
			case CHARACTERCLASS_Pikeman:     return "Cc";
			case CHARACTERCLASS_Atalanta:    return "Cmb";
			case CHARACTERCLASS_Knight:      return "Cma";
			case CHARACTERCLASS_Magician:    return "Cmd";
			case CHARACTERCLASS_Priestess:   return "Cmc";
			case CHARACTERCLASS_Assassin:    return "Ce";
			case CHARACTERCLASS_Shaman:      return "Cme";
			default:                         return "Cb";
		}
	}

	static const char * GetClassHeadModel( ECharacterClass eClass )
	{
		switch ( eClass )
		{
			case CHARACTERCLASS_Fighter:     return "char\\tmABCD\\Tmh-B01.inf";
			case CHARACTERCLASS_Mechanician: return "char\\tmABCD\\Tmh-A01.inf";
			case CHARACTERCLASS_Archer:      return "char\\tmABCD\\Tfh-D01.inf";
			case CHARACTERCLASS_Pikeman:     return "char\\tmABCD\\Tmh-C01.inf";
			case CHARACTERCLASS_Atalanta:    return "char\\tmABCD\\Mfh-B01.inf";
			case CHARACTERCLASS_Knight:      return "char\\tmABCD\\Mmh-A01.inf";
			case CHARACTERCLASS_Magician:    return "char\\tmABCD\\Mmh-D01.inf";
			case CHARACTERCLASS_Priestess:   return "char\\tmABCD\\Mfh-C01.inf";
			case CHARACTERCLASS_Assassin:    return "char\\tmABCD\\Tfh-E01.inf";
			case CHARACTERCLASS_Shaman:      return "char\\tmABCD\\Mmh-E01.inf";
			default:                         return "char\\tmABCD\\Tmh-B01.inf";
		}
	}

	static int FindItemPosByTypeAndLevel( EItemType eType, int iTargetLv, int iMaxLv, BOOL bPreferOneHand = FALSE )
	{
		if ( !pAllocItemTable || !ITEMSERVER || iTableItemCompressPosition == 0 )
			return -1;

		int iBestPos = -1;
		int iBestDiff = 0x7FFFFFFF;
		int iFallbackPos = -1;
		int iFallbackLv = 0x7FFFFFFF;

		for ( UINT u = 0; u < iTableItemCompressPosition; u++ )
		{
			ItemData & it = pAllocItemTable[u];
			if ( it.sBaseItemID.ToItemType() != eType )
				continue;

			if ( bPreferOneHand && (it.iItemSlotFlag == ITEMSLOTFLAG_LeftRightHand) )
				continue;

			DefinitionItem * psDef = ITEMSERVER->FindItemDefByCode( it.sBaseItemID.ToItemID() );
			int iLv = psDef ? psDef->sItem.iLevel : 1;
			if ( iLv <= 0 ) iLv = 1;

			if ( iLv < iFallbackLv )
			{
				iFallbackLv = iLv;
				iFallbackPos = (int)u;
			}

			if ( iLv <= iMaxLv )
			{
				int iDiff = abs( iLv - iTargetLv );
				if ( iDiff < iBestDiff || (iDiff == iBestDiff && iLv > iTargetLv) )
				{
					iBestDiff = iDiff;
					iBestPos = (int)u;
				}
			}
		}

		if ( iBestPos >= 0 )
			return iBestPos;
		if ( bPreferOneHand )
			return FindItemPosByTypeAndLevel( eType, iTargetLv, iMaxLv, FALSE );
		return iFallbackPos;
	}

	struct PacketBotUserEffectContainer : Packet
	{
		int iAmount;
		int iCounter;
		PacketUserEffect sEffect;
	};
}

CBotServerHandler::CBotServerHandler()
{
	ZeroMemory( &sBotData, sizeof( SBotServer ) * _MAX_BOTSERVER );
	ZeroMemory( baMapPopulated, sizeof( baMapPopulated ) );
	bAutoWorldEnabled = TRUE;
	dwNextAutoPopulateTime = 0;
	iNextGroupID = 1;
	dwNextPartyInviteGlobal = 0;
	dwNextPartyDataSync = 0;
	iBotPartyMode = PARTYMODE_Normal;
	iDefaultGearTier = BOTGEAR_Medium;
	dwNextNearRevealTime = 0;
	iPendingTownMapID = -1;
	iPendingTownIdx = 0;
	iPendingTownLimit = 0;
	iPendingTownX = 0;
	iPendingTownY = 0;
	iPendingTownZ = 0;
	iPendingTownBaseLv = 0;
	iPendingTownShopIdx = 0;
	dwNextTownSpawnTick = 0;
	ZeroMemory( baPriestessSpawned, sizeof( baPriestessSpawned ) );
}


CBotServerHandler::~CBotServerHandler()
{
}

SBotServer * CBotServerHandler::GetFreeSlot()
{
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( !sBotData[i].bValid )
		{
			return &sBotData[i];
		}
	}
	return NULL;
}

SBotServer * CBotServerHandler::FindBotByName( const char * pszCharName )
{
	if ( !pszCharName || pszCharName[0] == '\0' )
		return NULL;

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid && STRINGCOMPAREI( sBotData[i].sCharInfo.szName, pszCharName ) )
			return &sBotData[i];
	}
	return NULL;
}

BOOL CBotServerHandler::Inside( int iX, int iZ ) const
{
	if ( iX >= _RICARTEN_XMIN && iX <= _RICARTEN_XMAX )
	{
		if ( iZ >= _RICARTEN_ZMIN && iZ <= _RICARTEN_ZMAX )
			return TRUE;
	}
	return FALSE;
}

DWORD CBotServerHandler::AllocateBotObjectID()
{
	DWORD dwID = 0;
	__asm
	{
		PUSH EAX;
		PUSH ECX;
		MOV EAX, 0x0054CEE0;
		CALL EAX;
		MOV dwID, EAX;
		POP ECX;
		POP EAX;
	}
	return dwID;
}

void CBotServerHandler::ApplyBotStatsAndModel( SBotServer * psBotData )
{
	if ( !psBotData )
		return;

	int iLv = psBotData->sCharInfo.iLevel;
	if ( iLv < 1 )   iLv = 1;
	if ( iLv > 140 ) iLv = 140;
	psBotData->sCharInfo.iLevel = iLv;
	psBotData->sCharInfo.iRank = GetRankForLevel( iLv );

	int iGear = psBotData->iGearTier;
	if ( iGear < BOTGEAR_Low )  iGear = BOTGEAR_Low;
	if ( iGear > BOTGEAR_High ) iGear = BOTGEAR_High;

	float fGearMult = 1.0f;
	int iModelOffset = 0;
	if ( iGear == BOTGEAR_Low )       { fGearMult = 0.80f; iModelOffset = -1; }
	else if ( iGear == BOTGEAR_High ) { fGearMult = 1.35f; iModelOffset = 1; }

	if ( iLv >= 65 )      psBotData->sCharInfo.iMovementSpeed = 9;
	else if ( iLv >= 40 ) psBotData->sCharInfo.iMovementSpeed = 8;
	else if ( iLv >= 20 ) psBotData->sCharInfo.iMovementSpeed = 7;
	else                  psBotData->sCharInfo.iMovementSpeed = 6;

	psBotData->sCharInfo.iAttackSpeed = (iLv >= 60) ? 8 : ((iLv >= 30) ? 7 : 6);
	psBotData->sCharInfo.iMinDamage = (int)((6 + (iLv * 2)) * fGearMult);
	psBotData->sCharInfo.iMaxDamage = (int)((14 + (iLv * 3)) * fGearMult);
	if ( psBotData->sCharInfo.iMinDamage < 2 ) psBotData->sCharInfo.iMinDamage = 2;
	if ( psBotData->sCharInfo.iMaxDamage <= psBotData->sCharInfo.iMinDamage )
		psBotData->sCharInfo.iMaxDamage = psBotData->sCharInfo.iMinDamage + 4;

	int iMaxHP = (int)((200 + (iLv * 18)) * fGearMult);
	if ( iMaxHP > 30000 ) iMaxHP = 30000;
	BOOL bWasFull = (psBotData->sCharInfo.sHP.sMax <= 0 || psBotData->sCharInfo.sHP.sCur >= psBotData->sCharInfo.sHP.sMax);
	psBotData->sCharInfo.sHP.sMax = (short)iMaxHP;
	if ( bWasFull || psBotData->sCharInfo.sHP.sCur > iMaxHP )
		psBotData->sCharInfo.sHP.sCur = (short)iMaxHP;

	int iMaxMP = 220 + (iLv * 8);
	if ( iMaxMP > 30000 ) iMaxMP = 30000;
	psBotData->sCharInfo.sMP.sMax = (short)iMaxMP;
	psBotData->sCharInfo.sMP.sCur = (short)iMaxMP;
	psBotData->sCharInfo.sSP.sMax = 300;
	psBotData->sCharInfo.sSP.sCur = 300;

	int iBodyStep = 0;
	if ( iLv >= 65 )      iBodyStep = 3;
	else if ( iLv >= 40 ) iBodyStep = 2;
	else if ( iLv >= 20 ) iBodyStep = 1;
	iBodyStep += iModelOffset;
	if ( iBodyStep < 0 ) iBodyStep = 0;
	if ( iBodyStep > 3 ) iBodyStep = 3;

	static const char * k_aszBodyTiers[4] = { "001", "004", "008", "012" };
	ECharacterClass eClass = (ECharacterClass)psBotData->sCharInfo.iClass;
	STRINGFORMAT( psBotData->sCharInfo.Player.szBodyModel, "char\\tmABCD\\%s%s.ini", GetClassBodyPrefix( eClass ), k_aszBodyTiers[iBodyStep] );
	STRINGCOPY( psBotData->sCharInfo.Player.szHeadModel, GetClassHeadModel( eClass ) );
}

void CBotServerHandler::BroadcastBotUnitInfo( SBotServer * psBotData )
{
	if ( !psBotData || !psBotData->bValid )
		return;

	PacketGetUnitInfo sPacket;
	ZeroMemory( &sPacket, sizeof( PacketGetUnitInfo ) );
	sPacket.iLength = sizeof( PacketGetUnitInfo );
	sPacket.iHeader = PKTHDR_UnitInfoQuick;
	sPacket.dwObjectID = psBotData->dwObjectID;
	sPacket.iX = psBotData->iX;
	sPacket.iY = psBotData->iY;
	sPacket.iZ = psBotData->iZ;
	sPacket.ay = psBotData->sAngleY;
	CopyMemory( &sPacket.sCharInfo, &psBotData->sCharInfo, sizeof( CharacterData ) );

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( !pcUser || !pcUser->pcUserData || !pcUser->pcUserData->iID || !pcUser->IsValidAndInGame() )
			continue;
		BOOL bSameMap = (pcUser->pcUserData->iMapID == psBotData->iMapID || (psBotData->iMapID == MAPID_RicartenTown && Inside( pcUser->pcUserData->sPosition.iX, pcUser->pcUserData->sPosition.iZ )));
		if ( bSameMap )
			SENDPACKET( pcUser, &sPacket );
	}
}

void CBotServerHandler::SanitizeBotTitle( SBotServer * psBotData )
{
	if ( !psBotData )
		return;
	if ( IsEternalFlameTitle( psBotData->szTitle ) && psBotData->sCharInfo.iClass != CHARACTERCLASS_Priestess )
	{
		psBotData->szTitle[0] = '\0';
		psBotData->sTitleRarity = 0;
	}
}

void CBotServerHandler::EquipBotGear( SBotServer * psBotData, EBotGearTier eTier )
{
	if ( !psBotData )
		return;

	if ( eTier < BOTGEAR_Low )  eTier = BOTGEAR_Low;
	if ( eTier > BOTGEAR_High ) eTier = BOTGEAR_High;
	psBotData->iGearTier = (int)eTier;

	int iBotLv = psBotData->sCharInfo.iLevel > 0 ? psBotData->sCharInfo.iLevel : 1;
	int iTargetLv = iBotLv;
	int iMaxLv = iBotLv + 10;
	if ( eTier == BOTGEAR_Low )
	{
		iTargetLv = iBotLv > 15 ? (iBotLv - 15) : 1;
		iMaxLv = iBotLv > 10 ? (iBotLv - 5) : 10;
	}
	else if ( eTier == BOTGEAR_Medium )
	{
		iTargetLv = iBotLv > 10 ? iBotLv : 10;
		iMaxLv = iTargetLv + 12;
	}
	else
	{
		iTargetLv = iBotLv + 20;
		iMaxLv = iBotLv + 40;
	}

	psBotData->iPositionItemHandR = -1;
	psBotData->iPositionItemHandL = -1;
	psBotData->iPositionItemHandB = -1;

	ECharacterClass eClass = (ECharacterClass)psBotData->sCharInfo.iClass;
	switch ( eClass )
	{
		case CHARACTERCLASS_Fighter:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Axe, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Mechanician:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Hammer, iTargetLv, iMaxLv, TRUE );
			psBotData->iPositionItemHandL = FindItemPosByTypeAndLevel( ITEMTYPE_Shield, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Archer:
			psBotData->iPositionItemHandL = FindItemPosByTypeAndLevel( ITEMTYPE_Bow, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Pikeman:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Scythe, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Atalanta:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Javelin, iTargetLv, iMaxLv );
			psBotData->iPositionItemHandL = FindItemPosByTypeAndLevel( ITEMTYPE_Shield, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Knight:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Sword, iTargetLv, iMaxLv, TRUE );
			psBotData->iPositionItemHandL = FindItemPosByTypeAndLevel( ITEMTYPE_Shield, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Magician:
		case CHARACTERCLASS_Priestess:
			// Prefer 1H Wand + Orb so Priestess keeps crisp 1H swing & spell animations
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Wand, iTargetLv, iMaxLv, TRUE );
			psBotData->iPositionItemHandL = FindItemPosByTypeAndLevel( ITEMTYPE_Orb, iTargetLv, iMaxLv );
			break;
		case CHARACTERCLASS_Assassin:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Dagger, iTargetLv, iMaxLv );
			psBotData->iPositionItemHandL = psBotData->iPositionItemHandR;
			break;
		case CHARACTERCLASS_Shaman:
			psBotData->iPositionItemHandR = FindItemPosByTypeAndLevel( ITEMTYPE_Phantom, iTargetLv, iMaxLv );
			break;
		default:
			break;
	}

	if ( psBotData->iPositionItemHandR < 0 && psBotData->iPositionItemHandL < 0 )
		EquipStarterWeapon( psBotData, eClass );

	ApplyBotStatsAndModel( psBotData );
}

void CBotServerHandler::ApplyBotLevelAndRank( SBotServer * psBotData, int iLevel, BOOL bReequipGear, BOOL bBroadcast )
{
	if ( !psBotData )
		return;
	if ( iLevel < 1 )   iLevel = 1;
	if ( iLevel > 140 ) iLevel = 140;

	psBotData->sCharInfo.iLevel = iLevel;
	psBotData->sCharInfo.iRank = GetRankForLevel( iLevel );
	if ( bReequipGear )
		EquipBotGear( psBotData, (EBotGearTier)psBotData->iGearTier );
	else
		ApplyBotStatsAndModel( psBotData );

	if ( bBroadcast && psBotData->bValid )
		BroadcastBotUnitInfo( psBotData );
}

void CBotServerHandler::SetupPresetCharacter( SBotServer * psBotData, const char * pszCharName, ECharacterClass eClass, int iLevel )
{
	ZeroMemory( &psBotData->sCharInfo, sizeof( CharacterData ) );

	STRINGCOPY( psBotData->sCharInfo.szName, pszCharName );
	psBotData->sCharInfo.iType = CHARACTERTYPE_Player;
	psBotData->sCharInfo.iClass = eClass;
	psBotData->sCharInfo.iLevel = iLevel > 0 ? iLevel : 60;
	psBotData->sCharInfo.iShadowSize = 1;
	psBotData->iGearTier = iDefaultGearTier;

	ApplyBotStatsAndModel( psBotData );
}

void CBotServerHandler::EquipStarterWeapon( SBotServer * psBotData, ECharacterClass eClass )
{
	auto TryEquip = []( const char * const * ppNames, int iCount ) -> int
	{
		if ( !ITEMSERVER )
			return -1;
		for ( int i = 0; i < iCount; i++ )
		{
			char szBuf[64] = { 0 };
			STRINGCOPY( szBuf, ppNames[i] );
			int iPos = ITEMSERVER->FindItemPositionTable( szBuf );
			if ( iPos >= 0 )
				return iPos;
		}
		return -1;
	};

	const char * aszAxes[]     = { "Stone Axe", "Hand Axe", "Battle Axe", "Great Axe" };
	const char * aszHammers[]  = { "Stone Hammer", "Hammer", "War Hammer", "Mace" };
	const char * aszBows[]     = { "Short Bow", "Light Bow", "Long Bow", "Cross Bow" };
	const char * aszSpears[]   = { "Short Spear", "Spear", "Bill", "Scythe" };
	const char * aszJavelins[] = { "Short Javelin", "Javelin", "Iron Javelin" };
	const char * aszSwords[]   = { "Short Sword", "Sword", "Broad Sword", "Blade" };
	const char * aszWands[]    = { "Wooden Wand", "Wand", "Wooden Staff", "Staff" };
	const char * aszDaggers[]  = { "Dagger", "Short Dagger", "Dirk" };
	const char * aszShields[]  = { "Wooden Shield", "Buckler", "Round Shield", "Kite Shield" };

	psBotData->iPositionItemHandR = -1;
	psBotData->iPositionItemHandL = -1;
	psBotData->iPositionItemHandB = -1;

	switch ( eClass )
	{
		case CHARACTERCLASS_Fighter:
			psBotData->iPositionItemHandR = TryEquip( aszAxes, _countof( aszAxes ) );
			break;
		case CHARACTERCLASS_Mechanician:
			psBotData->iPositionItemHandR = TryEquip( aszHammers, _countof( aszHammers ) );
			psBotData->iPositionItemHandL = TryEquip( aszShields, _countof( aszShields ) );
			break;
		case CHARACTERCLASS_Archer:
			psBotData->iPositionItemHandL = TryEquip( aszBows, _countof( aszBows ) );
			break;
		case CHARACTERCLASS_Pikeman:
			psBotData->iPositionItemHandR = TryEquip( aszSpears, _countof( aszSpears ) );
			break;
		case CHARACTERCLASS_Atalanta:
			psBotData->iPositionItemHandR = TryEquip( aszJavelins, _countof( aszJavelins ) );
			psBotData->iPositionItemHandL = TryEquip( aszShields, _countof( aszShields ) );
			break;
		case CHARACTERCLASS_Knight:
			psBotData->iPositionItemHandR = TryEquip( aszSwords, _countof( aszSwords ) );
			psBotData->iPositionItemHandL = TryEquip( aszShields, _countof( aszShields ) );
			break;
		case CHARACTERCLASS_Magician:
		case CHARACTERCLASS_Priestess:
		case CHARACTERCLASS_Shaman:
			psBotData->iPositionItemHandR = TryEquip( aszWands, _countof( aszWands ) );
			break;
		case CHARACTERCLASS_Assassin:
			psBotData->iPositionItemHandR = TryEquip( aszDaggers, _countof( aszDaggers ) );
			psBotData->iPositionItemHandL = TryEquip( aszDaggers, _countof( aszDaggers ) );
			break;
		default:
			break;
	}
}

void CBotServerHandler::SetupDefaultShopItems( SBotServer * psBotData, int iShopPreset )
{
	ZeroMemory( psBotData->saShopItems, sizeof( psBotData->saShopItems ) );

	switch ( iShopPreset % 4 )
	{
		case 1: // Forces & Cores
			psBotData->saShopItems[0] = { TRUE, ITEMID_DevineForce,   "Devine Force",   120000,  8 };
			psBotData->saShopItems[1] = { TRUE, ITEMID_CelestoForce,  "Celesto Force",  220000,  8 };
			psBotData->saShopItems[2] = { TRUE, ITEMID_MirageForce,   "Mirage Force",   320000,  5 };
			psBotData->saShopItems[3] = { TRUE, ITEMID_InfernaForce,  "Inferna Force",  480000,  4 };
			psBotData->saShopItems[4] = { TRUE, ITEMID_TeleportCore,  "Teleport Core",   50000, 20 };
			psBotData->saShopItems[5] = { TRUE, ITEMID_RicartenCore,  "Ricarten Core",   25000, 15 };
			psBotData->saShopItems[6] = { TRUE, ITEMID_PillaiCore,    "Pillai Core",     25000, 15 };
			psBotData->saShopItems[7] = { TRUE, ITEMID_NaviskoCore,   "Navisko Core",    35000, 15 };
			break;

		case 2: // Sheltoms low/mid & Runes
			psBotData->saShopItems[0] = { TRUE, ITEMID_Lucidy,        "Lucidy",          15000, 12 };
			psBotData->saShopItems[1] = { TRUE, ITEMID_Sereno,        "Sereno",          25000, 10 };
			psBotData->saShopItems[2] = { TRUE, ITEMID_Fadeo,         "Fadeo",           35000, 10 };
			psBotData->saShopItems[3] = { TRUE, ITEMID_Sparky,        "Sparky",          50000,  8 };
			psBotData->saShopItems[4] = { TRUE, ITEMID_Raident,       "Raident",         75000,  8 };
			psBotData->saShopItems[5] = { TRUE, ITEMID_Transparo,     "Transparo",       95000,  6 };
			psBotData->saShopItems[6] = { TRUE, ITEMID_Murky,         "Murky",          130000,  6 };
			psBotData->saShopItems[7] = { TRUE, ITEMID_Nied,          "Nied",           180000,  5 };
			break;

		case 3: // Might Potions by class
			psBotData->saShopItems[0] = { TRUE, ITEMID_MightPotionFighter,     "Might Fighter",     80000, 10 };
			psBotData->saShopItems[1] = { TRUE, ITEMID_MightPotionMechanician, "Might Mech",        80000, 10 };
			psBotData->saShopItems[2] = { TRUE, ITEMID_MightPotionPikeman,     "Might Pikeman",     80000, 10 };
			psBotData->saShopItems[3] = { TRUE, ITEMID_MightPotionArcher,      "Might Archer",      80000, 10 };
			psBotData->saShopItems[4] = { TRUE, ITEMID_MightPotionKnight,      "Might Knight",      80000, 10 };
			psBotData->saShopItems[5] = { TRUE, ITEMID_MightPotionAtalanta,    "Might Atalanta",    80000, 10 };
			psBotData->saShopItems[6] = { TRUE, ITEMID_MightPotionMagician,    "Might Magician",    80000, 10 };
			psBotData->saShopItems[7] = { TRUE, ITEMID_MightPotionPriestess,   "Might Priestess",   80000, 10 };
			break;

		default: // High Sheltoms & Jera
			psBotData->saShopItems[0] = { TRUE, ITEMID_Jera,          "Jera",           150000, 10 };
			psBotData->saShopItems[1] = { TRUE, ITEMID_Devine,        "Devine Sheltom", 200000,  5 };
			psBotData->saShopItems[2] = { TRUE, ITEMID_Celesto,       "Celesto",        350000,  5 };
			psBotData->saShopItems[3] = { TRUE, ITEMID_Mirage,        "Mirage",         500000,  3 };
			psBotData->saShopItems[4] = { TRUE, ITEMID_Inferna,       "Inferna",        700000,  3 };
			psBotData->saShopItems[5] = { TRUE, ITEMID_Enigma,        "Enigma",         900000,  2 };
			psBotData->saShopItems[6] = { TRUE, ITEMID_Bellum,        "Bellum",        1200000,  2 };
			psBotData->saShopItems[7] = { TRUE, ITEMID_Oredo,         "Oredo",         1600000,  1 };
			break;
	}
}

UnitData * CBotServerHandler::FindNearestMonster( SBotServer * psBotData, int iMaxRange )
{
	if ( !UNITSERVER )
		return NULL;

	UnitData * pcBest = NULL;
	double dBestDist = (double)iMaxRange;

	for ( UINT i = 0; i < UNITSERVER->uUnitsInGame; i++ )
	{
		Unit * pcUnit = UNITSERVER->pcaUnitInGame[i];
		if ( !pcUnit || !pcUnit->pcUnitData )
			continue;

		UnitData * pcMon = pcUnit->pcUnitData;
		if ( !pcMon->bActive )
			continue;

		if ( pcMon->sCharacterData.iType != CHARACTERTYPE_Monster && pcMon->PkMode_CharState != CHARACTERTYPE_Monster )
			continue;

		if ( pcMon->sCharacterData.sHP.sCur <= 0 || pcMon->IsDead() )
			continue;

		if ( pcMon->iID == 0 || pcMon->pcOwner != NULL )
			continue;

		if ( pcMon->pcMap && pcMon->pcMap->pcBaseMap && pcMon->pcMap->pcBaseMap->iMapID != psBotData->iMapID )
			continue;

		int iDX = pcMon->sPosition.iX - psBotData->iX;
		int iDZ = pcMon->sPosition.iZ - psBotData->iZ;
		double dDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );

		if ( dDist < dBestDist )
		{
			dBestDist = dDist;
			pcBest = pcMon;
		}
	}

	return pcBest;
}

int CBotServerHandler::CountCompanionsForOwner( DWORD dwOwnerID )
{
	int iCount = 0;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid && sBotData[i].eMode == BOTMODE_Companion && sBotData[i].dwOwnerID == dwOwnerID )
			iCount++;
	}
	return iCount;
}

void CBotServerHandler::ReindexOwnerCompanions( DWORD dwOwnerID )
{
	int iSlot = 0;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid && sBotData[i].eMode == BOTMODE_Companion && sBotData[i].dwOwnerID == dwOwnerID )
		{
			sBotData[i].iGroupSlot = iSlot++;
		}
	}
}

void CBotServerHandler::SendPartyUpdateToOwner( User * pcUser )
{
	if ( !pcUser || !pcUser->pcUserData || !pcUser->pcUserData->pcSocketData || !pcUser->IsValidAndInGame() )
		return;

	DWORD dwOwnerID = (DWORD)pcUser->pcUserData->iID;
	PacketUpdateParty sPacket;
	ZeroMemory( &sPacket, sizeof( PacketUpdateParty ) );
	sPacket.iLength = sizeof( PacketUpdateParty );
	sPacket.iHeader = PKTHDR_UpdateParty;
	sPacket.cPartyMode = (char)iBotPartyMode;

	int iBotCount = 0;
	for ( int i = 0; i < _MAX_BOTSERVER && iBotCount < (MAX_PARTY_MEMBERS - 1); i++ )
	{
		SBotServer * p = &sBotData[i];
		if ( !p->bValid || p->eMode != BOTMODE_Companion || p->dwOwnerID != dwOwnerID )
			continue;

		PartyMember & m = sPacket.saMembers[1 + iBotCount];
		STRINGCOPY( m.szCharacterName, p->sCharInfo.szName );
		m.cCharacterClass = (char)p->sCharInfo.iClass;
		m.iClanID = 0;
		m.sData.iID = (int)p->dwObjectID;
		m.sData.sLevel = (short)p->sCharInfo.iLevel;
		m.sData.sHP = p->sCharInfo.sHP;
		m.sData.sMP = p->sCharInfo.sMP;
		m.sData.sPosition.iX = p->iX;
		m.sData.sPosition.iY = p->iY;
		m.sData.sPosition.iZ = p->iZ;
		iBotCount++;
	}

	if ( iBotCount == 0 )
	{
		sPacket.cMembersCount = 0;
		SENDPACKET( pcUser, &sPacket );
		return;
	}

	// Slot 0 = EL JUGADOR -> lo convierte automaticamente en lider de la party en el cliente
	PartyMember & leader = sPacket.saMembers[0];
	STRINGCOPY( leader.szCharacterName, pcUser->pcUserData->sCharacterData.szName );
	leader.cCharacterClass = (char)pcUser->pcUserData->sCharacterData.iClass;
	leader.iClanID = (int)pcUser->pcUserData->sCharacterData.iClanID;
	leader.sData.iID = pcUser->pcUserData->iID;
	leader.sData.sLevel = (short)pcUser->pcUserData->sCharacterData.iLevel;
	leader.sData.sHP = pcUser->pcUserData->sCharacterData.sHP;
	leader.sData.sMP = pcUser->pcUserData->sCharacterData.sMP;
	leader.sData.sPosition = pcUser->pcUserData->sPosition;

	sPacket.cMembersCount = (char)(1 + iBotCount);
	SENDPACKET( pcUser, &sPacket );
	SendPartyDataToOwner( pcUser );
}

void CBotServerHandler::SendPartyDataToOwner( User * pcUser )
{
	if ( !pcUser || !pcUser->pcUserData || !pcUser->pcUserData->pcSocketData || !pcUser->IsValidAndInGame() )
		return;

	DWORD dwOwnerID = (DWORD)pcUser->pcUserData->iID;
	PacketUpdatePartyData sPacket;
	ZeroMemory( &sPacket, sizeof( PacketUpdatePartyData ) );
	sPacket.iLength = sizeof( PacketUpdatePartyData );
	sPacket.iHeader = PKTHDR_UpdatePartyData;

	int iBotCount = 0;
	for ( int i = 0; i < _MAX_BOTSERVER && iBotCount < (MAX_PARTY_MEMBERS - 1); i++ )
	{
		SBotServer * p = &sBotData[i];
		if ( !p->bValid || p->eMode != BOTMODE_Companion || p->dwOwnerID != dwOwnerID )
			continue;

		PartyMemberData & md = sPacket.saMembers[1 + iBotCount];
		md.iID = (int)p->dwObjectID;
		md.sLevel = (short)p->sCharInfo.iLevel;
		md.sHP = p->sCharInfo.sHP;
		md.sMP = p->sCharInfo.sMP;
		md.sPosition.iX = p->iX;
		md.sPosition.iY = p->iY;
		md.sPosition.iZ = p->iZ;
		iBotCount++;
	}

	if ( iBotCount == 0 )
		return;

	PartyMemberData & ld = sPacket.saMembers[0];
	ld.iID = pcUser->pcUserData->iID;
	ld.sLevel = (short)pcUser->pcUserData->sCharacterData.iLevel;
	ld.sHP = pcUser->pcUserData->sCharacterData.sHP;
	ld.sMP = pcUser->pcUserData->sCharacterData.sMP;
	ld.sPosition = pcUser->pcUserData->sPosition;

	sPacket.cMembersCount = (char)(1 + iBotCount);
	SENDPACKET( pcUser, &sPacket );
}

void CBotServerHandler::SyncAllBotParties( DWORD dwNow )
{
	if ( dwNow < dwNextPartyDataSync )
		return;
	dwNextPartyDataSync = dwNow + 500;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( pcUser && pcUser->pcUserData && pcUser->pcUserData->iID && pcUser->IsValidAndInGame() )
		{
			if ( CountCompanionsForOwner( (DWORD)pcUser->pcUserData->iID ) > 0 )
				SendPartyDataToOwner( pcUser );
		}
	}
}

int CBotServerHandler::GetMoveStep( SBotServer * psBotData, DWORD dwDeltaMs, BOOL bRunning )
{
	if ( dwDeltaMs < 1 )   dwDeltaMs = 16;
	if ( dwDeltaMs > 120 ) dwDeltaMs = 120;

	int iSpeedStat = psBotData->sCharInfo.iMovementSpeed > 0 ? psBotData->sCharInfo.iMovementSpeed : 6;
	int iUnitsPerSec = bRunning
		? (21000 + iSpeedStat * 850)
		: (10000 + iSpeedStat * 350);

	return (int)(((LONGLONG)iUnitsPerSec * (LONGLONG)dwDeltaMs) / 1000);
}

short CBotServerHandler::PickClassSkill( ECharacterClass eClass, int iLevel, BOOL bHealing )
{
	int iLv = (iLevel >= 60) ? 7 : (iLevel >= 40 ? 5 : (iLevel >= 20 ? 3 : 1));
	int iSkillID = 0;

	if ( bHealing && eClass == CHARACTERCLASS_Priestess )
		return (short)((PriestessSkill::Healing << 8) | (iLv & 0xF));

	switch ( eClass )
	{
		case CHARACTERCLASS_Fighter:
			iSkillID = (iLevel >= 30 && (rand() % 2) == 0) ? FighterSkill::RageOfZecram : FighterSkill::DoubleImpact;
			break;
		case CHARACTERCLASS_Mechanician:
			iSkillID = (iLevel >= 40 && (rand() % 2) == 0) ? MechanicanSkill::GrandSmash : MechanicanSkill::Spark;
			break;
		case CHARACTERCLASS_Archer:
			iSkillID = (iLevel >= 20 && (rand() % 2) == 0) ? ArcherSkill::ArrowofRage : ArcherSkill::WindArrow;
			break;
		case CHARACTERCLASS_Pikeman:
			iSkillID = (iLevel >= 30 && (rand() % 2) == 0) ? PikemanSkill::ChainLance : PikemanSkill::Tornado;
			break;
		case CHARACTERCLASS_Atalanta:
			iSkillID = (iLevel >= 30 && (rand() % 2) == 0) ? AtalantaSkill::LightningJavelin : AtalantaSkill::SplitJavelin;
			break;
		case CHARACTERCLASS_Knight:
			iSkillID = (iLevel >= 40 && (rand() % 2) == 0) ? KnightSkill::GrandCross : KnightSkill::SwordBlast;
			break;
		case CHARACTERCLASS_Magician:
			iSkillID = (iLevel >= 50 && (rand() % 2) == 0) ? MagicianSkill::Meteorite : MagicianSkill::FireBall;
			break;
		case CHARACTERCLASS_Priestess:
			if ( iLevel >= 40 && (rand() % 2) == 0 )
				iSkillID = PriestessSkill::DivineLightning;
			else if ( iLevel >= 20 && (rand() % 3) == 0 )
				iSkillID = PriestessSkill::MultiSpark;
			else
				iSkillID = PriestessSkill::HolyBolt;
			break;
		case CHARACTERCLASS_Assassin:
			iSkillID = (iLevel >= 40 && (rand() % 2) == 0) ? AssassinSkill::GustSlash : AssassinSkill::Stinger;
			break;
		case CHARACTERCLASS_Shaman:
			iSkillID = (iLevel >= 35 && (rand() % 2) == 0) ? ShamanSkill::PhantomCall : ShamanSkill::DarkWave;
			break;
		default:
			return -1;
	}

	return (short)((iSkillID << 8) | (iLv & 0xF));
}

void CBotServerHandler::TryHealSelfOrParty( SBotServer * psBotData, DWORD dwNow )
{
	if ( dwNow < psBotData->dwNextHealTime )
		return;

	if ( psBotData->sCharInfo.sHP.sMax > 0 && psBotData->sCharInfo.sHP.sCur < (psBotData->sCharInfo.sHP.sMax * 55) / 100 )
	{
		int iHeal = (psBotData->sCharInfo.sHP.sMax * 35) / 100;
		int iNewHP = (int)psBotData->sCharInfo.sHP.sCur + iHeal;
		if ( iNewHP > psBotData->sCharInfo.sHP.sMax )
			iNewHP = psBotData->sCharInfo.sHP.sMax;
		psBotData->sCharInfo.sHP.sCur = (short)iNewHP;
		psBotData->dwNextHealTime = dwNow + 4500;

		if ( psBotData->sCharInfo.iClass == CHARACTERCLASS_Priestess )
		{
			psBotData->sActiveSkillCode = PickClassSkill( CHARACTERCLASS_Priestess, psBotData->sCharInfo.iLevel, TRUE );
			psBotData->dwAttackTargetSerial = psBotData->dwObjectID;
			psBotData->dwSkillAnimUntil = dwNow + 700;
			psBotData->sAttackSeq++;
		}
		return;
	}

	if ( psBotData->eMode != BOTMODE_Companion )
		return;

	if ( psBotData->sCharInfo.iClass != CHARACTERCLASS_Priestess && psBotData->sCharInfo.iClass != CHARACTERCLASS_Shaman )
		return;

	UserData * pcOwner = psBotData->dwOwnerID ? USERSERVER->GetUserdata( psBotData->dwOwnerID ) : NULL;
	if ( pcOwner && pcOwner->iID && pcOwner->iMapID == psBotData->iMapID )
	{
		int iCurHP = (int)pcOwner->sCharacterData.sHP.sCur;
		int iMaxHP = (int)pcOwner->sCharacterData.sHP.sMax;
		if ( iMaxHP > 0 && iCurHP > 0 && iCurHP < (iMaxHP * 80) / 100 )
		{
			int iHeal = 30 + (psBotData->sCharInfo.iLevel * 8);
			PacketHealing sHealPacket;
			ZeroMemory( &sHealPacket, sizeof( PacketHealing ) );
			sHealPacket.iLength     = sizeof( PacketHealing );
			sHealPacket.iHeader     = PKTHDR_Skill_Healing;
			sHealPacket.iHealAmount = iHeal;
			sHealPacket.iTargetID   = pcOwner->iID;
			sHealPacket.iCasterID   = psBotData->dwObjectID;
			SENDPACKET( pcOwner, &sHealPacket );

			psBotData->sActiveSkillCode = PickClassSkill( CHARACTERCLASS_Priestess, psBotData->sCharInfo.iLevel, TRUE );
			psBotData->dwAttackTargetSerial = (DWORD)pcOwner->iID;
			psBotData->dwSkillAnimUntil = dwNow + 750;
			psBotData->sAttackSeq++;
			psBotData->dwNextHealTime = dwNow + 5500;
			STRINGCOPY( psBotData->szTextSay, psBotData->bPermanent ? "Healing you! May the Flame protect you." : "Curando!" );
			psBotData->bSay = TRUE;
			return;
		}
	}

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * pAlly = &sBotData[i];
		if ( !pAlly->bValid || pAlly->eMode != BOTMODE_Companion || pAlly->dwOwnerID != psBotData->dwOwnerID )
			continue;
		if ( pAlly->sCharInfo.sHP.sMax > 0 && pAlly->sCharInfo.sHP.sCur < (pAlly->sCharInfo.sHP.sMax * 75) / 100 )
		{
			int iHeal = 35 + (psBotData->sCharInfo.iLevel * 7);
			int iNewHP = (int)pAlly->sCharInfo.sHP.sCur + iHeal;
			if ( iNewHP > pAlly->sCharInfo.sHP.sMax )
				iNewHP = pAlly->sCharInfo.sHP.sMax;
			pAlly->sCharInfo.sHP.sCur = (short)iNewHP;
			psBotData->sActiveSkillCode = PickClassSkill( CHARACTERCLASS_Priestess, psBotData->sCharInfo.iLevel, TRUE );
			psBotData->dwAttackTargetSerial = pAlly->dwObjectID;
			psBotData->dwSkillAnimUntil = dwNow + 700;
			psBotData->sAttackSeq++;
			psBotData->dwNextHealTime = dwNow + 5000;
			return;
		}
	}
}

BOOL CBotServerHandler::UpdateApproachInviteAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs )
{
	if ( psBotData->eMode != BOTMODE_Hunter || psBotData->dwApproachInviteUserID == 0 )
		return FALSE;

	UserData * pcTargetUser = USERSERVER->GetUserdata( psBotData->dwApproachInviteUserID );
	User * pcUser = pcTargetUser ? USERDATATOUSER( pcTargetUser ) : NULL;

	if ( !pcUser || !pcTargetUser || !pcTargetUser->iID || !pcUser->IsValidAndInGame() ||
		 pcTargetUser->iMapID != psBotData->iMapID || dwNow > psBotData->dwApproachEndTime ||
		 CountCompanionsForOwner( (DWORD)pcTargetUser->iID ) >= (MAX_PARTY_MEMBERS - 1) ||
		 (pcUser->bParty && pcUser->psParty) )
	{
		psBotData->dwApproachInviteUserID = 0;
		return FALSE;
	}

	int iDX = pcTargetUser->sPosition.iX - psBotData->iX;
	int iDZ = pcTargetUser->sPosition.iZ - psBotData->iZ;
	double dDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );

	if ( dDist > 90000.0 )
	{
		psBotData->dwApproachInviteUserID = 0;
		return FALSE;
	}

	psBotData->sAngleY = ComputePTAngle( iDX, iDZ );

	if ( dDist > 16000.0 )
	{
		int iStep = GetMoveStep( psBotData, dwDeltaMs, TRUE );
		double dScale = (double)iStep / (dDist > 1.0 ? dDist : 1.0);
		psBotData->iX += (int)(iDX * dScale);
		psBotData->iZ += (int)(iDZ * dScale);
		psBotData->iY = pcTargetUser->sPosition.iY;
		SnapBotToGround( psBotData );
		psBotData->bMoving = TRUE;
		psBotData->bRunning = TRUE;
		psBotData->bAttacking = FALSE;
		return TRUE;
	}

	psBotData->bMoving = FALSE;
	psBotData->bRunning = FALSE;
	psBotData->bAttacking = FALSE;
	psBotData->dwApproachInviteUserID = 0;
	psBotData->dwInvitedUserID = (DWORD)pcTargetUser->iID;
	psBotData->dwInviteExpireTime = dwNow + 15000;

	STRINGCOPY( psBotData->szTextSay, "Queres hacer party? Te mande solicitud!" );
	psBotData->bSay = TRUE;

	PacketRequestParty sReq;
	ZeroMemory( &sReq, sizeof( PacketRequestParty ) );
	sReq.iLength = sizeof( PacketRequestParty );
	sReq.iHeader = PKTHDR_RequestParty;
	sReq.iID = (int)psBotData->dwObjectID;
	sReq.iTargetID = pcTargetUser->iID;
	sReq.eState = PARTYSTATE_Success;
	STRINGCOPY( sReq.szCharacterName, psBotData->sCharInfo.szName );
	SENDPACKET( pcUser, &sReq );

	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> [Party] %s (Lv.%d) se acerco y te envio solicitud de grupo!", psBotData->sCharInfo.szName, psBotData->sCharInfo.iLevel );
	return TRUE;
}

BOOL CBotServerHandler::HasPendingInviteForUser( DWORD dwUserID, DWORD dwNow ) const
{
	if ( dwUserID == 0 )
		return FALSE;

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		const SBotServer * p = &sBotData[i];
		if ( !p->bValid || p->eMode == BOTMODE_Leaving )
			continue;
		if ( p->dwApproachInviteUserID == dwUserID && dwNow <= p->dwApproachEndTime )
			return TRUE;
		if ( p->dwInvitedUserID == dwUserID && dwNow <= p->dwInviteExpireTime )
			return TRUE;
	}
	return FALSE;
}

void CBotServerHandler::TryInviteNearbyPlayer( SBotServer * psBotData, DWORD dwNow )
{
	if ( psBotData->eMode != BOTMODE_Hunter || psBotData->iGroupSlot != 0 )
		return;
	if ( psBotData->dwApproachInviteUserID != 0 )
		return;
	if ( dwNow < dwNextPartyInviteGlobal || dwNow < psBotData->dwNextInviteCheckTime )
		return;

	psBotData->dwNextInviteCheckTime = dwNow + 5000;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( !pcUser || !pcUser->pcUserData || !pcUser->pcUserData->iID || !pcUser->IsValidAndInGame() )
			continue;
		if ( pcUser->pcUserData->iMapID != psBotData->iMapID )
			continue;
		if ( pcUser->bParty && pcUser->psParty )
			continue;
		if ( CountCompanionsForOwner( (DWORD)pcUser->pcUserData->iID ) >= (MAX_PARTY_MEMBERS - 1) )
			continue;
		if ( HasPendingInviteForUser( (DWORD)pcUser->pcUserData->iID, dwNow ) )
			continue;

		int iDX = pcUser->pcUserData->sPosition.iX - psBotData->iX;
		int iDZ = pcUser->pcUserData->sPosition.iZ - psBotData->iZ;
		double dDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );
		if ( dDist <= 65000.0 )
		{
			psBotData->dwApproachInviteUserID = (DWORD)pcUser->pcUserData->iID;
			psBotData->dwApproachEndTime = dwNow + 10000;
			psBotData->dwTargetMonsterID = 0;
			dwNextPartyInviteGlobal = dwNow + 45000;
			break;
		}
	}
}

void CBotServerHandler::UpdateRoamAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs )
{
	psBotData->bAttacking = FALSE;
	TryHealSelfOrParty( psBotData, dwNow );

	if ( !psBotData->bMoving )
	{
		if ( dwNow >= psBotData->dwNextMoveTime )
		{
			int iRadius = psBotData->iRoamRadius > 0 ? psBotData->iRoamRadius : 45000;
			int iCandX = psBotData->iHomeX + (rand() % (iRadius * 2 + 1)) - iRadius;
			int iCandZ = psBotData->iHomeZ + (rand() % (iRadius * 2 + 1)) - iRadius;
			int iOutX = psBotData->iHomeX;
			int iOutY = psBotData->iHomeY;
			int iOutZ = psBotData->iHomeZ;
			FindWalkableSpot( psBotData->iMapID, psBotData->iHomeX, psBotData->iHomeY, psBotData->iHomeZ, iCandX, iCandZ, iOutX, iOutY, iOutZ );
			psBotData->iTargetX = iOutX;
			psBotData->iTargetY = iOutY;
			psBotData->iTargetZ = iOutZ;
			psBotData->bMoving = TRUE;
			psBotData->bRunning = IsTownMap( psBotData->iMapID ) ? ((rand() % 100) < 40) : ((rand() % 3) != 0);
		}
	}
	else
	{
		int iDeltaX = psBotData->iTargetX - psBotData->iX;
		int iDeltaZ = psBotData->iTargetZ - psBotData->iZ;
		double dDist = std::sqrt( (double)iDeltaX * (double)iDeltaX + (double)iDeltaZ * (double)iDeltaZ );
		int iStep = GetMoveStep( psBotData, dwDeltaMs, psBotData->bRunning );

		if ( dDist <= (double)iStep )
		{
			psBotData->iX = psBotData->iTargetX;
			psBotData->iZ = psBotData->iTargetZ;
			psBotData->bMoving = FALSE;
			psBotData->bRunning = FALSE;
			psBotData->dwNextMoveTime = dwNow + 3000 + (rand() % 5000);
		}
		else
		{
			double dScale = (double)iStep / dDist;
			psBotData->iX += (int)(iDeltaX * dScale);
			psBotData->iZ += (int)(iDeltaZ * dScale);
			psBotData->sAngleY = ComputePTAngle( iDeltaX, iDeltaZ );
		}
		SnapBotToGround( psBotData );
	}

	if ( dwNow >= psBotData->dwNextChatTime )
	{
		const char * pszLine = k_aszBotChatLines[rand() % k_iBotChatLineCount];
		STRINGCOPY( psBotData->szTextSay, pszLine );
		psBotData->bSay = TRUE;
		// Relaxed ambient chat: 60 to 140 seconds per bot
		psBotData->dwNextChatTime = dwNow + 60000 + (rand() % 80000);
	}
}

void CBotServerHandler::UpdateShopAI( SBotServer * psBotData, DWORD dwNow )
{
	psBotData->bMoving = FALSE;
	psBotData->bRunning = FALSE;
	psBotData->bAttacking = FALSE;

	if ( dwNow >= psBotData->dwNextShopSignTime )
	{
		psBotData->dwNextShopSignTime = dwNow + 3000;
		for ( int j = 0; j < PLAYERS_MAX; j++ )
		{
			User * pcUser = USERDATATOUSER( &USERSDATA[j] );
			if ( pcUser && pcUser->pcUserData && pcUser->pcUserData->iID && pcUser->IsValidAndInGame() )
			{
				if ( pcUser->pcUserData->iMapID == psBotData->iMapID )
				{
					int iDX = pcUser->pcUserData->sPosition.iX - psBotData->iX;
					int iDZ = pcUser->pcUserData->sPosition.iZ - psBotData->iZ;
					int iDY = abs( pcUser->pcUserData->sPosition.iY - psBotData->iY );
					double dDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );
					if ( dDist <= 180000.0 && iDY <= 60000 )
					{
						CHATSERVER->SendPersonalShopChat( pcUser->pcUserData, psBotData->dwObjectID, "%s", psBotData->szShopTitle );
					}
				}
			}
		}
	}
}

void CBotServerHandler::UpdateHunterAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs )
{
	TryHealSelfOrParty( psBotData, dwNow );

	if ( UpdateApproachInviteAI( psBotData, dwNow, dwDeltaMs ) )
		return;

	TryInviteNearbyPlayer( psBotData, dwNow );

	if ( dwNow < psBotData->dwAttackAnimUntil || dwNow < psBotData->dwSkillAnimUntil )
	{
		psBotData->bAttacking = TRUE;
		psBotData->bMoving = FALSE;
		psBotData->bRunning = FALSE;
		return;
	}
	psBotData->bAttacking = FALSE;
	psBotData->sActiveSkillCode = -1;
	psBotData->dwAttackTargetSerial = 0;

	UnitData * pcTarget = NULL;

	if ( psBotData->dwTargetMonsterID )
	{
		for ( UINT i = 0; i < UNITSERVER->uUnitsInGame; i++ )
		{
			Unit * pcUnit = UNITSERVER->pcaUnitInGame[i];
			if ( pcUnit && pcUnit->pcUnitData && pcUnit->pcUnitData->iID == psBotData->dwTargetMonsterID )
			{
				UnitData * pcMon = pcUnit->pcUnitData;
				if ( pcMon->bActive && pcMon->GetCurrentHealth() > 0 && !pcMon->IsDead() )
				{
					pcTarget = pcMon;
				}
				break;
			}
		}
		if ( !pcTarget )
			psBotData->dwTargetMonsterID = 0;
	}

	if ( !pcTarget )
	{
		pcTarget = FindNearestMonster( psBotData, 150000 );
		if ( pcTarget )
			psBotData->dwTargetMonsterID = pcTarget->iID;
	}

	if ( !pcTarget )
	{
		UpdateRoamAI( psBotData, dwNow, dwDeltaMs );
		return;
	}

	int iDeltaX = pcTarget->sPosition.iX - psBotData->iX;
	int iDeltaZ = pcTarget->sPosition.iZ - psBotData->iZ;
	double dDist = std::sqrt( (double)iDeltaX * (double)iDeltaX + (double)iDeltaZ * (double)iDeltaZ );
	int iAttackRange = IsRangedClass( psBotData->sCharInfo.iClass ) ? 18000 : 7500;

	psBotData->sAngleY = ComputePTAngle( iDeltaX, iDeltaZ );

	if ( dDist > (double)iAttackRange )
	{
		int iStep = GetMoveStep( psBotData, dwDeltaMs, TRUE );
		double dScale = (double)iStep / dDist;
		psBotData->iX += (int)(iDeltaX * dScale);
		psBotData->iZ += (int)(iDeltaZ * dScale);
		psBotData->iY = pcTarget->sPosition.iY;
		SnapBotToGround( psBotData );
		psBotData->bMoving = TRUE;
		psBotData->bRunning = TRUE;
	}
	else
	{
		psBotData->bMoving = FALSE;
		psBotData->bRunning = FALSE;
		psBotData->iY = pcTarget->sPosition.iY;
		SnapBotToGround( psBotData );

		if ( dwNow >= psBotData->dwNextAttackTime )
		{
			psBotData->dwNextAttackTime = dwNow + 1150 + (rand() % 300);
			psBotData->bAttacking = TRUE;
			psBotData->dwAttackTargetSerial = (DWORD)pcTarget->iID;
			psBotData->sAttackSeq++;

			int iMin = psBotData->sCharInfo.iMinDamage;
			int iMax = psBotData->sCharInfo.iMaxDamage;
			int iDmg = iMin + (iMax > iMin ? (rand() % (iMax - iMin + 1)) : 0);
			if ( iDmg < 1 ) iDmg = 1;

			BOOL bIsCaster = (psBotData->sCharInfo.iClass == CHARACTERCLASS_Priestess ||
							  psBotData->sCharInfo.iClass == CHARACTERCLASS_Magician ||
							  psBotData->sCharInfo.iClass == CHARACTERCLASS_Shaman);
			BOOL bUseSkill = (dwNow >= psBotData->dwNextSkillTime);
			short sSkillCode = bUseSkill ? PickClassSkill( (ECharacterClass)psBotData->sCharInfo.iClass, psBotData->sCharInfo.iLevel, FALSE ) : -1;
			if ( bUseSkill && sSkillCode >= 0 )
			{
				psBotData->dwNextSkillTime = dwNow + (bIsCaster ? (1800 + (rand() % 900)) : (3500 + (rand() % 2000)));
				psBotData->dwSkillAnimUntil = dwNow + 780;
				psBotData->dwAttackAnimUntil = dwNow + 780;
				psBotData->sActiveSkillCode = sSkillCode;
				iDmg = (int)(iDmg * 1.45);
			}
			else
			{
				psBotData->dwSkillAnimUntil = 0;
				psBotData->dwAttackAnimUntil = dwNow + 680;
				psBotData->sActiveSkillCode = -1;
			}

			pcTarget->sAngle.iY = ComputePTAngle( psBotData->iX - pcTarget->sPosition.iX, psBotData->iZ - pcTarget->sPosition.iZ );
			pcTarget->pcTarget = NULL;

			// SOLO acreditar XP/drops si el bot esta en equipo/party con el jugador y dentro del rango
			UserData * pcCredit = NULL;
			if ( psBotData->eMode == BOTMODE_Companion && psBotData->dwOwnerID != 0 )
			{
				UserData * pcOwner = USERSERVER->GetUserdata( psBotData->dwOwnerID );
				if ( pcOwner && pcOwner->iID && pcOwner->iMapID == psBotData->iMapID )
				{
					int iODX = pcOwner->sPosition.iX - psBotData->iX;
					int iODZ = pcOwner->sPosition.iZ - psBotData->iZ;
					double dODist = std::sqrt( (double)iODX * (double)iODX + (double)iODZ * (double)iODZ );
					if ( dODist <= 180000.0 )
						pcCredit = pcOwner;
				}
			}

			pcTarget->TakeHealth( iDmg );
			MAPSERVER->SendUnitDamageInfoTextToNearbyPlayers( pcCredit, pcTarget, iDmg, bUseSkill, 0, bUseSkill ? EDamageTextType::Critical : EDamageTextType::Damage );

			if ( (rand() % 3) == 0 )
			{
				int iSelfHit = 8 + (pcTarget->sCharacterData.iLevel * 2);
				int iNewBotHP = (int)psBotData->sCharInfo.sHP.sCur - iSelfHit;
				if ( iNewBotHP < 10 ) iNewBotHP = 10;
				psBotData->sCharInfo.sHP.sCur = (short)iNewBotHP;
			}

			if ( pcTarget->GetCurrentHealth() <= 0 )
			{
				pcTarget->CheckHealthStatusAfterDamageReceived( pcCredit );
				if ( !pcCredit )
					pcTarget->pcKillerData = NULL;
				pcTarget->iFrameCounter = 130;
				pcTarget->Animate( ANIMATIONTYPE_Die );
				psBotData->dwTargetMonsterID = 0;

				if ( (rand() % 4) == 0 )
				{
					STRINGFORMAT( psBotData->szTextSay, "Muerto %s!", pcTarget->GetName() );
					psBotData->bSay = TRUE;
				}
			}
			else
			{
				pcTarget->sCharacterData.sHP.sCur = MONSTER_HP_OVERRIDE;
				if ( pcTarget->GetAnimation() != ANIMATIONTYPE_Die && pcTarget->GetAnimation() != ANIMATIONTYPE_Flinch )
					pcTarget->Animate( ANIMATIONTYPE_Flinch );
			}
		}
	}
}

void CBotServerHandler::UpdateLeavingAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs )
{
	psBotData->bAttacking = FALSE;

	if ( dwNow >= psBotData->dwLeaveEndTime )
	{
		PacketBotLogin sPacket;
		sPacket.iLength = sizeof( PacketBotLogin );
		sPacket.iHeader = PKTHDR_NetBotAdd;
		sPacket.dwObjectID = psBotData->dwObjectID;
		sPacket.bAdd = FALSE;
		NETSERVER->SendBotAdd( &sPacket );
		ZeroMemory( psBotData, sizeof( SBotServer ) );
		return;
	}

	int iDeltaX = psBotData->iTargetX - psBotData->iX;
	int iDeltaZ = psBotData->iTargetZ - psBotData->iZ;
	double dDist = std::sqrt( (double)iDeltaX * (double)iDeltaX + (double)iDeltaZ * (double)iDeltaZ );
	int iStep = GetMoveStep( psBotData, dwDeltaMs, TRUE );

	if ( dDist > 1.0 )
	{
		double dScale = (double)iStep / dDist;
		psBotData->iX += (int)(iDeltaX * dScale);
		psBotData->iZ += (int)(iDeltaZ * dScale);
		SnapBotToGround( psBotData );
		psBotData->sAngleY = ComputePTAngle( iDeltaX, iDeltaZ );
		psBotData->bMoving = TRUE;
		psBotData->bRunning = TRUE;
	}
}

void CBotServerHandler::UpdateCompanionAI( SBotServer * psBotData, DWORD dwNow, DWORD dwDeltaMs )
{
	UserData * pcOwner = psBotData->dwOwnerID ? USERSERVER->GetUserdata( psBotData->dwOwnerID ) : NULL;
	User * pcOwnerUser = pcOwner ? USERDATATOUSER( pcOwner ) : NULL;
	if ( !pcOwner || !pcOwner->iID || !pcOwnerUser || !pcOwnerUser->IsValidAndInGame() )
	{
		psBotData->eMode = BOTMODE_Hunter;
		psBotData->dwOwnerID = 0;
		return;
	}

	TryHealSelfOrParty( psBotData, dwNow );

	double dFormAngle = (double)(psBotData->iGroupSlot % 5) * 1.256637;
	int iGoalX = pcOwner->sPosition.iX + (int)(std::cos( dFormAngle ) * 11000.0);
	int iGoalZ = pcOwner->sPosition.iZ + (int)(std::sin( dFormAngle ) * 11000.0);

	int iDX = pcOwner->sPosition.iX - psBotData->iX;
	int iDZ = pcOwner->sPosition.iZ - psBotData->iZ;
	double dOwnerDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );

	int iGDX = iGoalX - psBotData->iX;
	int iGDZ = iGoalZ - psBotData->iZ;
	double dGoalDist = std::sqrt( (double)iGDX * (double)iGDX + (double)iGDZ * (double)iGDZ );

	if ( pcOwner->iMapID != psBotData->iMapID || dOwnerDist > 180000.0 )
	{
		psBotData->iMapID = pcOwner->iMapID;
		psBotData->sCharInfo.sMapID = (short)pcOwner->iMapID;
		psBotData->iX = iGoalX;
		psBotData->iY = pcOwner->sPosition.iY;
		psBotData->iZ = iGoalZ;
		SnapBotToGround( psBotData );
		psBotData->iHomeX = psBotData->iX;
		psBotData->iHomeY = psBotData->iY;
		psBotData->iHomeZ = psBotData->iZ;
		psBotData->dwTargetMonsterID = 0;
		return;
	}

	if ( dOwnerDist <= 75000.0 && (dwNow < psBotData->dwAttackAnimUntil || dwNow < psBotData->dwSkillAnimUntil) )
	{
		psBotData->bAttacking = TRUE;
		psBotData->bMoving = FALSE;
		psBotData->bRunning = FALSE;
		return;
	}

	if ( dOwnerDist > 55000.0 )
	{
		psBotData->dwTargetMonsterID = 0;
		int iStep = GetMoveStep( psBotData, dwDeltaMs, TRUE );
		double dScale = (double)iStep / (dGoalDist > 1.0 ? dGoalDist : 1.0);
		psBotData->iX += (int)(iGDX * dScale);
		psBotData->iZ += (int)(iGDZ * dScale);
		psBotData->iY = pcOwner->sPosition.iY;
		SnapBotToGround( psBotData );
		psBotData->sAngleY = ComputePTAngle( iGDX, iGDZ );
		psBotData->bMoving = TRUE;
		psBotData->bRunning = TRUE;
		psBotData->bAttacking = FALSE;
		return;
	}

	UnitData * pcMon = FindNearestMonster( psBotData, 100000 );
	if ( pcMon )
	{
		UpdateHunterAI( psBotData, dwNow, dwDeltaMs );
		return;
	}

	if ( dGoalDist > 9000.0 )
	{
		BOOL bRun = (dGoalDist > 22000.0);
		int iStep = GetMoveStep( psBotData, dwDeltaMs, bRun );
		if ( dGoalDist <= (double)iStep )
		{
			psBotData->iX = iGoalX;
			psBotData->iZ = iGoalZ;
			psBotData->bMoving = FALSE;
			psBotData->bRunning = FALSE;
		}
		else
		{
			double dScale = (double)iStep / dGoalDist;
			psBotData->iX += (int)(iGDX * dScale);
			psBotData->iZ += (int)(iGDZ * dScale);
			psBotData->sAngleY = ComputePTAngle( iGDX, iGDZ );
			psBotData->bMoving = TRUE;
			psBotData->bRunning = bRun;
		}
		psBotData->iY = pcOwner->sPosition.iY;
		SnapBotToGround( psBotData );
		psBotData->bAttacking = FALSE;
	}
	else
	{
		psBotData->bMoving = FALSE;
		psBotData->bRunning = FALSE;
		psBotData->bAttacking = FALSE;
	}
}

BOOL CBotServerHandler::JoinBotTeam( User * pcUser, const char * pszCharName )
{
	if ( !pcUser || !pcUser->pcUserData )
		return FALSE;

	SBotServer * psBot = FindBotByName( pszCharName );
	if ( !psBot || psBot->eMode == BOTMODE_Leaving )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> Bot '%s' no encontrado.", pszCharName ? pszCharName : "" );
		return FALSE;
	}

	int iCurrentTeam = CountCompanionsForOwner( (DWORD)pcUser->pcUserData->iID );
	if ( iCurrentTeam >= (MAX_PARTY_MEMBERS - 1) )
	{
		CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> Tu equipo ya esta lleno (maximo 6 miembros)." );
		return FALSE;
	}

	psBot->eMode = BOTMODE_Companion;
	psBot->dwOwnerID = (DWORD)pcUser->pcUserData->iID;
	psBot->dwApproachInviteUserID = 0;
	psBot->dwInvitedUserID = 0;
	psBot->iGroupSlot = iCurrentTeam;
	psBot->dwNextHealTime = TICKCOUNT + 1000;
	psBot->bAutoAI = TRUE;
	if ( psBot->bPermanent && pcUser->pcUserData->sCharacterData.iLevel > 0 )
		ApplyBotLevelAndRank( psBot, pcUser->pcUserData->sCharacterData.iLevel, TRUE, TRUE );
	STRINGCOPY( psBot->szTextSay, psBot->bPermanent ? "The Eternal Flame walks with you!" : "Voy contigo, lider!" );
	psBot->bSay = TRUE;
	SendPartyUpdateToOwner( pcUser );
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s se unio a tu party! Ahora eres el lider.", psBot->sCharInfo.szName );
	return TRUE;
}

BOOL CBotServerHandler::LeaveBotTeam( User * pcUser, const char * pszCharName )
{
	SBotServer * psBot = FindBotByName( pszCharName );
	if ( !psBot )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> Bot '%s' no encontrado.", pszCharName ? pszCharName : "" );
		return FALSE;
	}

	DWORD dwPrevOwner = psBot->dwOwnerID;
	if ( psBot->bPermanent )
		ReturnBotHome( psBot );
	else
	{
		psBot->eMode = BOTMODE_Hunter;
		psBot->dwOwnerID = 0;
		psBot->dwTargetMonsterID = 0;
		STRINGCOPY( psBot->szTextSay, "Nos vemos luego!" );
		psBot->bSay = TRUE;
	}
	if ( dwPrevOwner )
	{
		ReindexOwnerCompanions( dwPrevOwner );
		UserData * pcOwnerData = USERSERVER->GetUserdata( dwPrevOwner );
		if ( pcOwnerData )
			SendPartyUpdateToOwner( USERDATATOUSER( pcOwnerData ) );
	}
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s salio de tu party.", psBot->sCharInfo.szName );
	return TRUE;
}

BOOL CBotServerHandler::AcceptBotInvite( User * pcUser )
{
	if ( !pcUser || !pcUser->pcUserData )
		return FALSE;

	DWORD dwNow = TICKCOUNT;
	DWORD dwUserID = (DWORD)pcUser->pcUserData->iID;
	SBotServer * psBest = NULL;
	DWORD dwBestExpire = 0;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid && sBotData[i].eMode != BOTMODE_Leaving &&
			 sBotData[i].dwInvitedUserID == dwUserID && dwNow <= (sBotData[i].dwInviteExpireTime + 15000) )
		{
			if ( !psBest || sBotData[i].dwInviteExpireTime >= dwBestExpire )
			{
				psBest = &sBotData[i];
				dwBestExpire = sBotData[i].dwInviteExpireTime;
			}
		}
	}

	if ( psBest )
		return HandleNativePartyJoin( pcUser, (int)psBest->dwObjectID );

	CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> No tienes invitaciones de bots activas." );
	return FALSE;
}

BOOL CBotServerHandler::DeclineBotInvite( User * pcUser )
{
	if ( !pcUser || !pcUser->pcUserData )
		return FALSE;

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid && sBotData[i].dwInvitedUserID == (DWORD)pcUser->pcUserData->iID )
		{
			sBotData[i].dwInvitedUserID = 0;
			STRINGCOPY( sBotData[i].szTextSay, "Dale, suerte!" );
			sBotData[i].bSay = TRUE;
			CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Rechazaste la invitacion de %s.", sBotData[i].sCharInfo.szName );
			return TRUE;
		}
	}

	CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> No tienes invitaciones de bots activas." );
	return FALSE;
}

BOOL CBotServerHandler::HandleNativePartyJoin( User * pcUser, int iBotObjectID )
{
	if ( !pcUser || !pcUser->pcUserData )
		return FALSE;

	DWORD dwNow = TICKCOUNT;
	DWORD dwUserID = (DWORD)pcUser->pcUserData->iID;
	DWORD dwBotID = (DWORD)iBotObjectID;
	SBotServer * psInviter = NULL;

	// 1) Match exacto por dwObjectID o sCharInfo.iID
	if ( dwBotID != 0 )
	{
		for ( int i = 0; i < _MAX_BOTSERVER; i++ )
		{
			if ( sBotData[i].bValid && sBotData[i].eMode != BOTMODE_Leaving &&
				 (sBotData[i].dwObjectID == dwBotID || (DWORD)sBotData[i].sCharInfo.iID == dwBotID) )
			{
				psInviter = &sBotData[i];
				break;
			}
		}
	}

	// 2) Respaldo: si el paquete llego con ID=0 o desactualizado, buscar la invitacion mas reciente
	if ( !psInviter )
	{
		DWORD dwBestExpire = 0;
		for ( int i = 0; i < _MAX_BOTSERVER; i++ )
		{
			SBotServer * p = &sBotData[i];
			if ( p->bValid && p->eMode != BOTMODE_Leaving &&
				 p->dwInvitedUserID == dwUserID && dwNow <= (p->dwInviteExpireTime + 15000) )
			{
				if ( !psInviter || p->dwInviteExpireTime >= dwBestExpire )
				{
					psInviter = p;
					dwBestExpire = p->dwInviteExpireTime;
				}
			}
		}
	}

	if ( !psInviter )
	{
		// Si tampoco es un jugador real conectado, avisar en chat para no fallar en silencio
		if ( iBotObjectID == 0 || !USERDATABYID( iBotObjectID ) )
		{
			CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> [Party] No se encontro el bot para unirte (ID=%u). Usa /BotAccept.", dwBotID );
			return TRUE;
		}
		return FALSE;
	}

	// Limpiar cualquier otra invitacion pendiente hacia este jugador
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid )
		{
			if ( sBotData[i].dwInvitedUserID == dwUserID )
				sBotData[i].dwInvitedUserID = 0;
			if ( sBotData[i].dwApproachInviteUserID == dwUserID )
				sBotData[i].dwApproachInviteUserID = 0;
		}
	}

	int iCurrent = CountCompanionsForOwner( dwUserID );
	if ( iCurrent >= (MAX_PARTY_MEMBERS - 1) )
	{
		CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> Tu party ya esta llena (maximo 6 miembros)." );
		return TRUE;
	}

	int iGroupID = psInviter->iGroupID;
	int iJoined = 0;

	for ( int i = 0; i < _MAX_BOTSERVER && iCurrent < (MAX_PARTY_MEMBERS - 1); i++ )
	{
		SBotServer * p = &sBotData[i];
		if ( p->bValid && p->eMode != BOTMODE_Leaving && p->eMode != BOTMODE_Shop &&
			 (p == psInviter || (iGroupID > 0 && p->iGroupID == iGroupID)) )
		{
			p->eMode = BOTMODE_Companion;
			p->dwOwnerID = dwUserID;
			p->dwApproachInviteUserID = 0;
			p->dwInvitedUserID = 0;
			p->iGroupSlot = iCurrent;
			p->dwNextHealTime = dwNow + 1000;
			p->bAutoAI = TRUE;
			if ( p->bPermanent && pcUser->pcUserData->sCharacterData.iLevel > 0 )
				ApplyBotLevelAndRank( p, pcUser->pcUserData->sCharacterData.iLevel, TRUE, TRUE );
			iCurrent++;
			iJoined++;
		}
	}

	SendPartyUpdateToOwner( pcUser );
	STRINGCOPY( psInviter->szTextSay, "Genial! Ahora eres el lider!" );
	psInviter->bSay = TRUE;
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Te uniste con %d bot(s)! Ahora eres el lider de la party.", iJoined );
	return TRUE;
}

BOOL CBotServerHandler::HandleNativePartyAccept( User * pcUser, PacketRequestParty * psPacket )
{
	if ( !pcUser || !pcUser->pcUserData || !psPacket )
		return FALSE;
	int iID = psPacket->iID ? psPacket->iID : psPacket->iTargetID;
	return HandleNativePartyJoin( pcUser, iID );
}

BOOL CBotServerHandler::HandleNativePartyInviteBot( User * pcUser, PacketRequestParty * psPacket )
{
	if ( !pcUser || !pcUser->pcUserData || !psPacket || psPacket->iTargetID == 0 )
		return FALSE;

	DWORD dwBotID = (DWORD)psPacket->iTargetID;
	SBotServer * psBot = NULL;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		if ( sBotData[i].bValid && (sBotData[i].dwObjectID == dwBotID || (DWORD)sBotData[i].sCharInfo.iID == dwBotID) )
		{
			psBot = &sBotData[i];
			break;
		}
	}

	if ( !psBot )
	{
		if ( !USERDATABYID( psPacket->iTargetID ) )
		{
			CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> [Party] No se encontro bot/jugador para invitar (ID=%u).", dwBotID );
			return TRUE;
		}
		return FALSE;
	}

	if ( psBot->eMode == BOTMODE_Shop || psBot->eMode == BOTMODE_Leaving )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> %s no esta disponible para party ahora.", psBot->sCharInfo.szName );
		return TRUE;
	}

	DWORD dwUserID = (DWORD)pcUser->pcUserData->iID;
	if ( psBot->eMode == BOTMODE_Companion && psBot->dwOwnerID == dwUserID )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> %s ya esta en tu party!", psBot->sCharInfo.szName );
		return TRUE;
	}

	if ( psBot->eMode == BOTMODE_Companion && psBot->dwOwnerID != 0 && psBot->dwOwnerID != dwUserID )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> %s ya esta en otra party.", psBot->sCharInfo.szName );
		return TRUE;
	}

	int iCurrent = CountCompanionsForOwner( dwUserID );
	if ( iCurrent >= (MAX_PARTY_MEMBERS - 1) )
	{
		CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> Tu party ya esta llena (maximo 6 miembros)." );
		return TRUE;
	}

	psBot->eMode = BOTMODE_Companion;
	psBot->dwOwnerID = dwUserID;
	psBot->dwApproachInviteUserID = 0;
	psBot->dwInvitedUserID = 0;
	psBot->iGroupSlot = iCurrent;
	psBot->dwNextHealTime = TICKCOUNT + 1000;
	psBot->bAutoAI = TRUE;

	SendPartyUpdateToOwner( pcUser );
	if ( psBot->bPermanent )
	{
		if ( pcUser->pcUserData->sCharacterData.iLevel > 0 )
			ApplyBotLevelAndRank( psBot, pcUser->pcUserData->sCharacterData.iLevel, TRUE, TRUE );
		STRINGCOPY( psBot->szTextSay, "The Eternal Flame walks with you!" );
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s <%s> se unio a tu party!", psBot->sCharInfo.szName, psBot->szTitle );
	}
	else
	{
		STRINGCOPY( psBot->szTextSay, "Claro, voy contigo lider!" );
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s acepto tu invitacion y se unio a tu party!", psBot->sCharInfo.szName );
	}
	psBot->bSay = TRUE;
	return TRUE;
}

BOOL CBotServerHandler::HandleNativePartyAction( User * pcUser, PacketActionParty * psPacket )
{
	if ( !pcUser || !pcUser->pcUserData || !psPacket )
		return FALSE;

	DWORD dwUserID = (DWORD)pcUser->pcUserData->iID;
	if ( CountCompanionsForOwner( dwUserID ) == 0 )
		return FALSE;

	switch ( psPacket->eAction )
	{
		case PARTYACTION_Leave:
		case PARTYACTION_DisbandParty:
		case PARTYACTION_DisbandRaid:
		{
			for ( int i = 0; i < _MAX_BOTSERVER; i++ )
			{
				SBotServer * p = &sBotData[i];
				if ( p->bValid && p->eMode == BOTMODE_Companion && p->dwOwnerID == dwUserID )
				{
					if ( p->bPermanent )
						ReturnBotHome( p );
					else
					{
						p->eMode = BOTMODE_Hunter;
						p->dwOwnerID = 0;
						p->dwTargetMonsterID = 0;
						STRINGCOPY( p->szTextSay, "Nos vemos!" );
						p->bSay = TRUE;
					}
				}
			}
			SendPartyUpdateToOwner( pcUser );
			CHATSERVER->SendChat( pcUser, CHATCOLOR_Global, "> Saliste de la party. Los bots seguiran cazando solos." );
			return TRUE;
		}

		case PARTYACTION_Kick:
		{
			DWORD dwKickID = (DWORD)psPacket->iUserID;
			for ( int i = 0; i < _MAX_BOTSERVER; i++ )
			{
				SBotServer * p = &sBotData[i];
				if ( p->bValid && p->eMode == BOTMODE_Companion && p->dwOwnerID == dwUserID && p->dwObjectID == dwKickID )
				{
					BOOL bWasPerm = p->bPermanent;
					if ( bWasPerm )
						ReturnBotHome( p );
					else
					{
						p->eMode = BOTMODE_Hunter;
						p->dwOwnerID = 0;
						p->dwTargetMonsterID = 0;
						STRINGCOPY( p->szTextSay, "Ok, me voy a cazar solo!" );
						p->bSay = TRUE;
					}
					ReindexOwnerCompanions( dwUserID );
					SendPartyUpdateToOwner( pcUser );
					if ( bWasPerm )
						CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s regreso a su puesto.", p->sCharInfo.szName );
					else
						CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Expulsaste a %s de la party. Ahora cazara solo.", p->sCharInfo.szName );
					return TRUE;
				}
			}
			return TRUE;
		}

		case PARTYACTION_ChangeMode:
		{
			iBotPartyMode = (iBotPartyMode == PARTYMODE_Normal) ? PARTYMODE_Hunt : PARTYMODE_Normal;
			SendPartyUpdateToOwner( pcUser );
			CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Party cambiada a modo: %s", iBotPartyMode == PARTYMODE_Normal ? "Normal" : "Hunt" );
			return TRUE;
		}

		case PARTYACTION_Delegate:
		{
			CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> Los bots no pueden ser lideres de la party." );
			return TRUE;
		}

		default:
			break;
	}

	return FALSE;
}

void CBotServerHandler::SnapBotToGround( SBotServer * psBotData )
{
	if ( !psBotData || psBotData->iMapID < 0 || psBotData->iMapID >= NUM_MAPS || !MAPSDATA )
		return;

	Map * pcMap = MAPSDATA + psBotData->iMapID;
	if ( !pcMap || !pcMap->pcStage )
		return;

	int iRefY = psBotData->iY;
	int iGroundY = pcMap->pcStage->GetHighestPoint( psBotData->iX, iRefY + (32 << 8), psBotData->iZ, 0x2000 );
	if ( iGroundY != (-32767) && abs( iGroundY - iRefY ) <= 0x2000 )
	{
		psBotData->iY = iGroundY;
		return;
	}

	int iFallbackY = pcMap->pcStage->GetHighestPoint( psBotData->iX, psBotData->iZ );
	if ( iFallbackY != (-32767) && (iRefY == 0 || abs( iFallbackY - iRefY ) <= 0x2500) )
	{
		psBotData->iY = iFallbackY;
	}
}

void CBotServerHandler::ReturnBotHome( SBotServer * psBotData )
{
	if ( !psBotData )
		return;
	psBotData->eMode = BOTMODE_AFK;
	psBotData->dwOwnerID = 0;
	psBotData->dwTargetMonsterID = 0;
	psBotData->dwApproachInviteUserID = 0;
	psBotData->dwInvitedUserID = 0;
	psBotData->bMoving = FALSE;
	psBotData->bRunning = FALSE;
	psBotData->bAttacking = FALSE;
	psBotData->sActiveSkillCode = -1;
	psBotData->iMapID = psBotData->iHomeMapID;
	psBotData->sCharInfo.sMapID = (short)psBotData->iHomeMapID;
	psBotData->iX = psBotData->iHomeX;
	psBotData->iY = psBotData->iHomeY;
	psBotData->iZ = psBotData->iHomeZ;
	psBotData->iPrevX = psBotData->iHomeX;
	psBotData->iPrevY = psBotData->iHomeY;
	psBotData->iPrevZ = psBotData->iHomeZ;
	psBotData->sCharInfo.sHP.sCur = psBotData->sCharInfo.sHP.sMax;
	psBotData->dwNextEffectSyncTime = 0;
	psBotData->bWasNearPlayer = FALSE;
	psBotData->bWasNearDialog = FALSE;
	psBotData->dwAttackTargetSerial = 0;
	psBotData->dwNextDialogTime = TICKCOUNT + 6000;
	STRINGCOPY( psBotData->szTextSay, "I return to watch over the Flame." );
	psBotData->bSay = TRUE;
}

void CBotServerHandler::SendBotEffectToPlayer( User * pcUser, SBotServer * psBotData )
{
	if ( !pcUser || !pcUser->pcUserData || !psBotData )
		return;
	SanitizeBotTitle( psBotData );
	if ( psBotData->sTitleRarity == 0 || psBotData->szTitle[0] == '\0' )
		return;
	PacketBotUserEffectContainer sContainer;
	ZeroMemory( &sContainer, sizeof( PacketBotUserEffectContainer ) );
	sContainer.iLength = sizeof( PacketBotUserEffectContainer );
	sContainer.iHeader = PKTHDR_UnitStatusContainer;
	sContainer.iAmount = 1;
	sContainer.iCounter = 0;
	sContainer.sEffect.iLength = sizeof( PacketUserEffect );
	sContainer.sEffect.iHeader = PKTHDR_Effect_User;
	sContainer.sEffect.iUniqueUserID = (int)psBotData->dwObjectID;
	sContainer.sEffect.sTitleRarity = psBotData->sTitleRarity;
	sContainer.sEffect.sPlayerAuraId = psBotData->sPlayerAuraId;
	sContainer.sEffect.sDialogSkinId = 0;
	STRINGCOPY( sContainer.sEffect.szTitle, psBotData->szTitle );
	SENDPACKET( pcUser, &sContainer );
}

void CBotServerHandler::SendBotStatusToNearby( SBotServer * psBotData, DWORD dwNow )
{
	PacketPlayDataGroupBot sPacketGroup;
	ZeroMemory( &sPacketGroup, sizeof( PacketPlayDataGroupBot ) );

	sPacketGroup.iLength = sizeof( PacketPlayDataGroupBot );
	sPacketGroup.iHeader = PKTHDR_UnitStatusContainer;
	sPacketGroup.iPlayDataCount = 1;

	sPacketGroup.sPlayData.iLength = sizeof( PacketPlayData ) + sizeof( PlayBufferData );
	sPacketGroup.sPlayData.iHeader = PKTHDR_PlayData;
	sPacketGroup.sPlayData.dwObjectID = psBotData->dwObjectID;
	sPacketGroup.sPlayData.bEventInfo[0] = 100;
	sPacketGroup.sPlayData.bEventInfo[1] = 0xB7; // AI Bot marker for UnitGame::HandlePacketUnitStatus
	sPacketGroup.sPlayData.sMapID = (short)psBotData->iMapID;
	sPacketGroup.sPlayData.sSecondMapID = (short)psBotData->iMapID;
	sPacketGroup.sPlayData.sUnk = (short)psBotData->iMapID;
	sPacketGroup.sPlayData.sHp[0] = psBotData->sCharInfo.sHP.sCur;
	sPacketGroup.sPlayData.sHp[1] = psBotData->sCharInfo.sHP.sMax;
	sPacketGroup.sPlayData.sHPLong.iMin = psBotData->sCharInfo.sHP.sCur;
	sPacketGroup.sPlayData.sHPLong.iMax = psBotData->sCharInfo.sHP.sMax;
	sPacketGroup.sPlayData.sMP = psBotData->sCharInfo.sMP;
	sPacketGroup.sPlayData.sSP = psBotData->sCharInfo.sSP;
	sPacketGroup.sPlayData.iLevel = psBotData->sCharInfo.iLevel;
	sPacketGroup.sPlayData.saSpeed[0] = (short)psBotData->sCharInfo.iAttackSpeed;
	sPacketGroup.sPlayData.saSpeed[1] = (short)psBotData->sCharInfo.iMovementSpeed;
	sPacketGroup.sPlayData.sAngleY = psBotData->sAngleY;
	sPacketGroup.sPlayData.iPlayBuffCount = 1;

	sPacketGroup.sPlayBuffData.iCount = 1;
	sPacketGroup.sPlayBuffData.sPlayBuff.iX = psBotData->iX;
	sPacketGroup.sPlayBuffData.sPlayBuff.iY = psBotData->iY;
	sPacketGroup.sPlayBuffData.sPlayBuff.iZ = psBotData->iZ;
	sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[0] = 0;
	sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[1] = psBotData->sAngleY;
	sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[2] = psBotData->sAttackSeq;

	BOOL bWaitBearer = (psBotData->bPermanent && psBotData->eMode == BOTMODE_AFK && psBotData->dwOwnerID == 0);
	BOOL bCastingSkill = (!bWaitBearer && psBotData->dwSkillAnimUntil > TICKCOUNT && psBotData->sActiveSkillCode >= 0);
	if ( bWaitBearer )
		sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[3] = (short)ANIMATIONTYPE_Taunt; // 0x230 En Espera del Portador
	else if ( bCastingSkill )
		sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[3] = (short)ANIMATIONTYPE_Skill;
	else if ( psBotData->bAttacking )
		sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[3] = (short)ANIMATIONTYPE_Attack;
	else if ( psBotData->bMoving )
		sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[3] = psBotData->bRunning ? (short)ANIMATIONTYPE_Running : (short)ANIMATIONTYPE_Walking;
	else
		sPacketGroup.sPlayBuffData.sPlayBuff.saAngle[3] = (short)ANIMATIONTYPE_Idle;

	// Unique sentinel matched by game.dll (EXE.cpp) to drive native Animate() smoothly
	sPacketGroup.sPlayBuffData.sPlayBuff.dwFrame = 0xFFFF0051;
	sPacketGroup.sPlayBuffData.sPlayBuff.sStickItems[0] = (short)psBotData->iPositionItemHandB;
	sPacketGroup.sPlayBuffData.sPlayBuff.sStickItems[1] = (short)psBotData->iPositionItemHandL;
	sPacketGroup.sPlayBuffData.sPlayBuff.sStickItems[2] = (short)psBotData->iPositionItemHandR;
	sPacketGroup.sPlayBuffData.sPlayBuff.sStickItems[3] = bCastingSkill ? psBotData->sActiveSkillCode : (short)-1;
	DWORD dwSerialOut = psBotData->dwAttackTargetSerial ? psBotData->dwAttackTargetSerial : psBotData->dwTargetMonsterID;
	sPacketGroup.sPlayBuffData.sPlayBuff.dwTargetSerial = (!bWaitBearer && (psBotData->bAttacking || bCastingSkill)) ? dwSerialOut : 0;

	BOOL bSendEffect = (psBotData->sTitleRarity != 0 && psBotData->szTitle[0] != '\0' && dwNow >= psBotData->dwNextEffectSyncTime);
	if ( bSendEffect )
		psBotData->dwNextEffectSyncTime = dwNow + 2500;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( pcUser && pcUser->pcUserData && pcUser->pcUserData->iID && pcUser->IsValidAndInGame() )
		{
			BOOL bSameMap = (pcUser->pcUserData->iMapID == psBotData->iMapID || (psBotData->iMapID == MAPID_RicartenTown && Inside( pcUser->pcUserData->sPosition.iX, pcUser->pcUserData->sPosition.iZ )));
			if ( !bSameMap )
				continue;

			BOOL bIsOwner = (psBotData->eMode == BOTMODE_Companion && psBotData->dwOwnerID == (DWORD)pcUser->pcUserData->iID);
			int iDX = pcUser->pcUserData->sPosition.iX - psBotData->iX;
			int iDZ = pcUser->pcUserData->sPosition.iZ - psBotData->iZ;
			double dDistSq = (double)iDX * (double)iDX + (double)iDZ * (double)iDZ;

			// Cull distant bots (> 280k XZ) so clients never load an entire city of 3D models at once
			if ( !bIsOwner && dDistSq > (280000.0 * 280000.0) )
				continue;

			if ( psBotData->bSay && psBotData->eMode != BOTMODE_Shop && dDistSq <= (180000.0 * 180000.0) )
				CHATSERVER->SendUserBoxChat( pcUser->pcUserData, psBotData->dwObjectID, "%s: %s", psBotData->sCharInfo.szName, psBotData->szTextSay );

			SENDPACKET( pcUser, &sPacketGroup );

			if ( bSendEffect )
				SendBotEffectToPlayer( pcUser, psBotData );
		}
	}
	psBotData->bSay = FALSE;
}

BOOL CBotServerHandler::CreateBot(const char * pszCharName, int iX, int iY, int iZ )
{
	SBotServer * psBotData = GetFreeSlot();
	if ( psBotData )
	{
		char szFileName[128] = { 0 };
		STRINGFORMAT( szFileName, "..\\Login\\Data\\Character\\%s.chr", pszCharName );
		FILE * fp = NULL;
		fopen_s( &fp, szFileName, "rb" );
		if ( fp )
		{
			ZeroMemory( psBotData, sizeof( SBotServer ) );
			fseek( fp, 0x10, SEEK_SET );
			fread( &psBotData->sCharInfo, sizeof( CharacterData ), 1, fp );
			fclose( fp );
			psBotData->iPrevX	= iX;
			psBotData->iPrevY	= iY;
			psBotData->iPrevZ	= iZ;
			psBotData->iX		= iX;
			psBotData->iY		= iY;
			psBotData->iZ		= iZ;
			psBotData->iHomeX	= iX;
			psBotData->iHomeY	= iY;
			psBotData->iHomeZ	= iZ;
			psBotData->iMapID	= MAPID_RicartenTown;
			psBotData->iRoamRadius = 0;
			psBotData->iPositionItemHandL = -1;
			psBotData->iPositionItemHandR = -1;
			psBotData->iPositionItemHandB = -1;
			DWORD dwID = AllocateBotObjectID();
			psBotData->sCharInfo.iID = dwID;
			psBotData->dwObjectID	= dwID;
			psBotData->bValid		= TRUE;
			psBotData->bAutoAI		= FALSE;
			psBotData->eMode		= BOTMODE_IdleRoam;
			psBotData->sActiveSkillCode = -1;
			psBotData->dwLastMoveTick = TICKCOUNT;
			PacketBotLogin sPacket;
			sPacket.iLength = sizeof( PacketBotLogin );
			sPacket.iHeader = PKTHDR_NetBotAdd;
			sPacket.dwObjectID = dwID;
			sPacket.bAdd = TRUE;
			STRINGCOPY( sPacket.szCharName, psBotData->sCharInfo.szName );
			NETSERVER->SendBotAdd( &sPacket );
			return TRUE;
		}
	}
	return FALSE;
}

BOOL CBotServerHandler::CreateBotPreset( const char * pszCharName, ECharacterClass eClass, int iLevel, int iX, int iY, int iZ, int iMapID, int iRoamRadius, EBotMode eMode, const char * pszShopTitle )
{
	if ( !pszCharName || pszCharName[0] == '\0' )
		return FALSE;

	SBotServer * psBotData = GetFreeSlot();
	if ( !psBotData )
		return FALSE;

	ZeroMemory( psBotData, sizeof( SBotServer ) );
	SetupPresetCharacter( psBotData, pszCharName, eClass, iLevel );

	DWORD dwID = AllocateBotObjectID();
	psBotData->sCharInfo.iID	= dwID;
	psBotData->dwObjectID		= dwID;
	psBotData->eMode			= eMode;
	psBotData->iPrevX			= iX;
	psBotData->iPrevY			= iY;
	psBotData->iPrevZ			= iZ;
	psBotData->iX				= iX;
	psBotData->iY				= iY;
	psBotData->iZ				= iZ;
	psBotData->iHomeX			= iX;
	psBotData->iHomeY			= iY;
	psBotData->iHomeZ			= iZ;
	psBotData->iTargetX			= iX;
	psBotData->iTargetY			= iY;
	psBotData->iTargetZ			= iZ;
	psBotData->iMapID			= iMapID;
	psBotData->iHomeMapID		= iMapID;
	psBotData->sCharInfo.sMapID	= (short)iMapID;
	SnapBotToGround( psBotData );
	psBotData->iHomeY			= psBotData->iY;
	psBotData->iPrevY			= psBotData->iY;
	psBotData->iTargetY		= psBotData->iY;
	psBotData->iRoamRadius		= iRoamRadius;
	EquipBotGear( psBotData, (EBotGearTier)iDefaultGearTier );
	psBotData->bMoving			= FALSE;
	psBotData->bRunning			= FALSE;
	psBotData->bAttacking		= FALSE;
	psBotData->bAutoAI			= TRUE;
	psBotData->dwTime			= TICKCOUNT + 100;
	psBotData->dwLastMoveTick	= TICKCOUNT;
	psBotData->sActiveSkillCode	= -1;
	psBotData->dwNextMoveTime	= TICKCOUNT + 1000 + (rand() % 3000);
	psBotData->dwNextChatTime	= TICKCOUNT + 25000 + (rand() % 45000);
	psBotData->dwNextAttackTime = TICKCOUNT + 500;
	psBotData->dwNextSkillTime	= TICKCOUNT + 2500 + (rand() % 2500);
	psBotData->dwNextHealTime	= TICKCOUNT + 1500;
	psBotData->dwNextInviteCheckTime = TICKCOUNT + 4000 + (rand() % 4000);
	psBotData->dwNextShopSignTime = TICKCOUNT + 2500 + (rand() % 4500);

	if ( eMode == BOTMODE_Shop )
	{
		if ( pszShopTitle && pszShopTitle[0] != '\0' )
			STRINGCOPY( psBotData->szShopTitle, pszShopTitle );
		else
			STRINGCOPY( psBotData->szShopTitle, "Vendo Jera / Sheltoms! (/BotShopList)" );
		SetupDefaultShopItems( psBotData );
	}

	psBotData->bValid = TRUE;

	PacketBotLogin sPacket;
	sPacket.iLength = sizeof( PacketBotLogin );
	sPacket.iHeader = PKTHDR_NetBotAdd;
	sPacket.dwObjectID = dwID;
	sPacket.bAdd = TRUE;
	STRINGCOPY( sPacket.szCharName, psBotData->sCharInfo.szName );
	NETSERVER->SendBotAdd( &sPacket );

	return TRUE;
}

BOOL CBotServerHandler::ListBotShop( User * pcUser, const char * pszCharName )
{
	SBotServer * psBot = FindBotByName( pszCharName );
	if ( !psBot || psBot->eMode != BOTMODE_Shop )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> Tienda bot '%s' no encontrada.", pszCharName ? pszCharName : "" );
		return FALSE;
	}

	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> === Tienda de %s ===", psBot->sCharInfo.szName );
	for ( int i = 0; i < _MAX_BOTSHOP_ITEMS; i++ )
	{
		if ( psBot->saShopItems[i].bValid && psBot->saShopItems[i].iStock > 0 )
		{
			CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Normal, "  [%d] %s - %d gold (x%d)",
				i + 1, psBot->saShopItems[i].szName, psBot->saShopItems[i].iPrice, psBot->saShopItems[i].iStock );
		}
	}
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Usa: /BotBuy %s <slot>", psBot->sCharInfo.szName );
	return TRUE;
}

BOOL CBotServerHandler::BuyFromBotShop( User * pcUser, const char * pszCharName, int iSlot )
{
	if ( !pcUser || !pcUser->IsValidAndInGame() )
		return FALSE;

	SBotServer * psBot = FindBotByName( pszCharName );
	if ( !psBot || psBot->eMode != BOTMODE_Shop )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> Tienda bot '%s' no encontrada.", pszCharName ? pszCharName : "" );
		return FALSE;
	}

	int iIdx = iSlot - 1;
	if ( iIdx < 0 || iIdx >= _MAX_BOTSHOP_ITEMS || !psBot->saShopItems[iIdx].bValid || psBot->saShopItems[iIdx].iStock <= 0 )
	{
		CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> Slot invalido o sin stock." );
		return FALSE;
	}

	SBotShopItem * psItem = &psBot->saShopItems[iIdx];
	if ( pcUser->pcUserData->GetGold() < psItem->iPrice )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> No tienes suficiente oro (necesitas %d gold).", psItem->iPrice );
		return FALSE;
	}

	CHARACTERSERVER->GiveGOLD( pcUser, -psItem->iPrice, WHEREID_PersonalShop );
	ITEMSERVER->SendItemData( pcUser, psItem->iItemID, EItemSource::PlayerShop );
	psItem->iStock--;

	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Compraste %s de %s por %d gold!", psItem->szName, psBot->sCharInfo.szName, psItem->iPrice );
	CHATSERVER->SendUserBoxChat( pcUser->pcUserData, psBot->dwObjectID, "%s: Gracias por tu compra!", psBot->sCharInfo.szName );
	return TRUE;
}

int CBotServerHandler::CleanBotsArea( User * pcUser, int iRadius )
{
	if ( !pcUser || !pcUser->pcUserData )
		return 0;

	int iMapID = pcUser->pcUserData->iMapID;
	int iPX = pcUser->pcUserData->sPosition.iX;
	int iPZ = pcUser->pcUserData->sPosition.iZ;
	int iCount = 0;
	BOOL bSpoke = FALSE;
	DWORD dwNow = TICKCOUNT;

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBot = sBotData + i;
		if ( !psBot->bValid || psBot->eMode == BOTMODE_Leaving )
			continue;

		// No desaparecer bots permanentes ni los que estan en grupo/party con el jugador
		if ( psBot->bPermanent || psBot->eMode == BOTMODE_Companion || (psBot->dwOwnerID != 0 && psBot->dwOwnerID == (DWORD)pcUser->pcUserData->iID) )
			continue;

		if ( psBot->iMapID != iMapID )
			continue;

		int iDX = psBot->iX - iPX;
		int iDZ = psBot->iZ - iPZ;
		double dDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );
		if ( dDist > (double)iRadius )
			continue;

		// Run away in the opposite direction from the player
		if ( dDist < 10.0 )
		{
			iDX = (rand() % 2000) - 1000;
			iDZ = (rand() % 2000) - 1000;
			if ( iDX == 0 && iDZ == 0 ) iDX = 1000;
			dDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );
		}

		double dScale = 220000.0 / dDist;
		psBot->iTargetX = psBot->iX + (int)(iDX * dScale);
		psBot->iTargetZ = psBot->iZ + (int)(iDZ * dScale);
		psBot->sAngleY = ComputePTAngle( psBot->iTargetX - psBot->iX, psBot->iTargetZ - psBot->iZ );
		psBot->eMode = BOTMODE_Leaving;
		psBot->bMoving = TRUE;
		psBot->bRunning = TRUE;
		psBot->bAttacking = FALSE;
		psBot->bAutoAI = TRUE;
		psBot->dwLeaveEndTime = dwNow + 4500;
		psBot->dwTime = dwNow;

		if ( !bSpoke )
		{
			STRINGCOPY( psBot->szTextSay, "Bueno, es hora de volver a la ciudad!" );
			psBot->bSay = TRUE;
			bSpoke = TRUE;
		}
		iCount++;
	}
	return iCount;
}

int CBotServerHandler::DeleteAllBots()
{
	int iDeleted = 0;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psBotData->bValid )
		{
			DWORD dwPrevOwner = (psBotData->eMode == BOTMODE_Companion) ? psBotData->dwOwnerID : 0;
			PacketBotLogin sPacket;
			sPacket.iLength = sizeof( PacketBotLogin );
			sPacket.iHeader = PKTHDR_NetBotAdd;
			sPacket.dwObjectID = psBotData->dwObjectID;
			sPacket.bAdd = FALSE;
			NETSERVER->SendBotAdd( &sPacket );
			ZeroMemory( psBotData, sizeof( SBotServer ) );
			if ( dwPrevOwner )
			{
				UserData * pcOwnerData = USERSERVER->GetUserdata( dwPrevOwner );
				if ( pcOwnerData )
					SendPartyUpdateToOwner( USERDATATOUSER( pcOwnerData ) );
			}
			iDeleted++;
		}
	}
	ZeroMemory( baMapPopulated, sizeof( baMapPopulated ) );
	ZeroMemory( baPriestessSpawned, sizeof( baPriestessSpawned ) );
	iPendingTownMapID = -1;
	iPendingTownIdx = 0;
	iPendingTownLimit = 0;
	return iDeleted;
}

BOOL CBotServerHandler::DeleteBot(const char * pszCharName )
{
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psBotData->bValid && STRINGCOMPAREI( psBotData->sCharInfo.szName, pszCharName ) )
		{
			DWORD dwPrevOwner = (psBotData->eMode == BOTMODE_Companion) ? psBotData->dwOwnerID : 0;
			PacketBotLogin sPacket;
			sPacket.iLength = sizeof( PacketBotLogin );
			sPacket.iHeader = PKTHDR_NetBotAdd;
			sPacket.dwObjectID = psBotData->dwObjectID;
			sPacket.bAdd = FALSE;
			NETSERVER->SendBotAdd( &sPacket );
			ZeroMemory( psBotData, sizeof( SBotServer ) );
			if ( dwPrevOwner )
			{
				ReindexOwnerCompanions( dwPrevOwner );
				UserData * pcOwnerData = USERSERVER->GetUserdata( dwPrevOwner );
				if ( pcOwnerData )
					SendPartyUpdateToOwner( USERDATATOUSER( pcOwnerData ) );
			}
			return TRUE;
		}
	}
	return FALSE;
}

BOOL CBotServerHandler::IsOnlineBot( const char * pszCharName )
{
	return FindBotByName( pszCharName ) != NULL;
}

void CBotServerHandler::AddGameBot( struct PacketBotLogin * psPacket )
{
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psPacket->bAdd )
		{
			if ( !psBotData->bValid )
			{
				STRINGCOPY( psBotData->sCharInfo.szName, psPacket->szCharName );
				psBotData->dwObjectID = psPacket->dwObjectID;
				psBotData->bValid = TRUE;
				break;
			}
		}
		else
		{
			if ( psBotData->bValid && psBotData->dwObjectID == psPacket->dwObjectID )
			{
				STRINGCOPY( psBotData->sCharInfo.szName, "" );
				psBotData->dwObjectID = 0;
				psBotData->bValid = FALSE;
				break;
			}
		}
	}
}

void CBotServerHandler::OnGetUnitInfo( User * pcUser, PacketSimple * psPacket )
{
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psBotData->bValid && psBotData->dwObjectID == (DWORD)psPacket->iUnk2 )
		{
			PacketGetUnitInfo sPacket;
			ZeroMemory( &sPacket, sizeof( PacketGetUnitInfo ) );
			sPacket.iLength = sizeof( PacketGetUnitInfo );
			sPacket.iHeader = PKTHDR_UnitInfoQuick;
			sPacket.dwObjectID = psBotData->dwObjectID;
			sPacket.iX = psBotData->iX;
			sPacket.iY = psBotData->iY;
			sPacket.iZ = psBotData->iZ;
			sPacket.ay = psBotData->sAngleY;
			CopyMemory( &sPacket.sCharInfo, &psBotData->sCharInfo, sizeof( CharacterData ) );
			SENDPACKET( pcUser, &sPacket );
			break;
		}
	}
}

BOOL CBotServerHandler::SetItemHand( int iHand, char * pszCharName, char * pszItemName )
{
	SBotServer * psBotData = FindBotByName( pszCharName );
	if ( !psBotData )
		return FALSE;

	if ( iHand == 1 )
	{
		psBotData->iPositionItemHandL = ITEMSERVER->FindItemPositionTable( pszItemName );
		if ( psBotData->iPositionItemHandL == -1 )
			return FALSE;
	}
	else if ( iHand == 2 )
	{
		psBotData->iPositionItemHandR = ITEMSERVER->FindItemPositionTable( pszItemName );
		if ( psBotData->iPositionItemHandR == -1 )
			return FALSE;
	}
	else if ( iHand == 3 )
	{
		psBotData->iPositionItemHandB = ITEMSERVER->FindItemPositionTable( pszItemName );
		if ( psBotData->iPositionItemHandB == -1 )
			return FALSE;
	}
	return TRUE;
}

BOOL CBotServerHandler::SetBotSay( char * pszCharName, char * pszText )
{
	SBotServer * psBotData = FindBotByName( pszCharName );
	if ( !psBotData )
		return FALSE;

	STRINGCOPY( psBotData->szTextSay, pszText );
	psBotData->bSay = TRUE;
	return TRUE;
}

BOOL CBotServerHandler::IsTownMap( int iMapID ) const
{
	return (iMapID == MAPID_RicartenTown ||
			iMapID == MAPID_PillaiTown ||
			iMapID == MAPID_NaviskoTown ||
			iMapID == MAPID_Eura ||
			iMapID == MAPID_Atlantis ||
			iMapID == MAPID_BattleTown);
}

BOOL CBotServerHandler::HasPlayerInMap( int iMapID )
{
	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( pcUser && pcUser->pcUserData && pcUser->pcUserData->iID && pcUser->IsValidAndInGame() )
		{
			if ( pcUser->pcUserData->iMapID == iMapID )
				return TRUE;
		}
	}
	return FALSE;
}

int CBotServerHandler::CountBotsInMap( int iMapID, BOOL bExcludeCompanions )
{
	int iCount = 0;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * p = &sBotData[i];
		if ( !p->bValid || p->eMode == BOTMODE_Leaving || p->iMapID != iMapID )
			continue;
		if ( bExcludeCompanions && p->eMode == BOTMODE_Companion )
			continue;
		iCount++;
	}
	return iCount;
}

BOOL CBotServerHandler::IsValidMapPosition( int iMapID, int iX, int iY, int iZ ) const
{
	if ( iX == 0 && iZ == 0 )
		return FALSE;

	if ( iMapID == MAPID_RicartenTown && !Inside( iX, iZ ) )
		return FALSE;

	if ( iMapID >= 0 && iMapID < NUM_MAPS && MAPSDATA )
	{
		Map * pcMap = MAPSDATA + iMapID;
		if ( pcMap && pcMap->pcStage )
		{
			int iGroundY = pcMap->pcStage->GetHighestPoint( iX, iY + (32 << 8), iZ, 0x3000 );
			if ( iGroundY == (-32767) )
				iGroundY = pcMap->pcStage->GetHighestPoint( iX, iZ );
			if ( iGroundY == (-32767) )
				return FALSE;
		}
	}

	return TRUE;
}

BOOL CBotServerHandler::FindWalkableSpot( int iMapID, int iOriginX, int iOriginY, int iOriginZ, int iTargetX, int iTargetZ, int & outX, int & outY, int & outZ, int iMaxHeightDiff ) const
{
	outX = iOriginX;
	outY = iOriginY;
	outZ = iOriginZ;

	if ( iMapID < 0 || iMapID >= NUM_MAPS || !MAPSDATA || !(MAPSDATA + iMapID)->pcStage )
	{
		outX = iTargetX;
		outZ = iTargetZ;
		return TRUE;
	}

	Map * pcMap = MAPSDATA + iMapID;
	auto TestSpot = [&]( int iCX, int iCZ, int & iResY ) -> BOOL
	{
		if ( iMapID == MAPID_RicartenTown && !Inside( iCX, iCZ ) )
			return FALSE;
		int iH = pcMap->pcStage->GetHighestPoint( iCX, iOriginY + (32 << 8), iCZ, iMaxHeightDiff );
		if ( iH != (-32767) && abs( iH - iOriginY ) <= iMaxHeightDiff )
		{
			iResY = iH;
			return TRUE;
		}
		return FALSE;
	};

	int iTestY = iOriginY;
	if ( TestSpot( iTargetX, iTargetZ, iTestY ) )
	{
		outX = iTargetX;
		outY = iTestY;
		outZ = iTargetZ;
		return TRUE;
	}

	// Ring search around the desired offset to avoid walls, roofs, fountains, or cliffs
	static const int k_aiProbeRadii[] = { 6000, 12000, 18000 };
	for ( int r = 0; r < _countof( k_aiProbeRadii ); r++ )
	{
		int iRad = k_aiProbeRadii[r];
		for ( int a = 0; a < 8; a++ )
		{
			double dAng = (6.2831853 * (double)a) / 8.0;
			int iCX = iTargetX + (int)(std::cos( dAng ) * (double)iRad);
			int iCZ = iTargetZ + (int)(std::sin( dAng ) * (double)iRad);
			if ( TestSpot( iCX, iCZ, iTestY ) )
			{
				outX = iCX;
				outY = iTestY;
				outZ = iCZ;
				return TRUE;
			}
		}
	}

	// Fallback to valid player ground height so bot is never hidden underground/on roof
	if ( TestSpot( iOriginX, iOriginZ, iTestY ) )
		outY = iTestY;
	return FALSE;
}

BOOL CBotServerHandler::FindWalkableDistrictSpot( int iMapID, int iRefY, int iAnchorX, int iAnchorZ, int & outX, int & outY, int & outZ ) const
{
	outX = iAnchorX;
	outY = iRefY;
	outZ = iAnchorZ;

	if ( iMapID < 0 || iMapID >= NUM_MAPS || !MAPSDATA || !(MAPSDATA + iMapID)->pcStage )
		return FALSE;

	Map * pcMap = MAPSDATA + iMapID;
	auto TestDistrict = [&]( int iCX, int iCZ, int & iResY ) -> BOOL
	{
		if ( iMapID == MAPID_RicartenTown && !Inside( iCX, iCZ ) )
			return FALSE;
		int iH = pcMap->pcStage->GetHighestPoint( iCX, iCZ );
		if ( iH == (-32767) )
			return FALSE;
		// Reject roofs or deep cliffs far above/below town baseline ground
		if ( iRefY != 0 && abs( iH - iRefY ) > 0x7000 )
			return FALSE;
		iResY = iH;
		return TRUE;
	};

	int iTestY = iRefY;
	if ( TestDistrict( iAnchorX, iAnchorZ, iTestY ) )
	{
		outX = iAnchorX;
		outY = iTestY;
		outZ = iAnchorZ;
		return TRUE;
	}

	static const int k_aiRadii[] = { 10000, 22000, 38000, 58000 };
	for ( int r = 0; r < _countof( k_aiRadii ); r++ )
	{
		int iRad = k_aiRadii[r];
		for ( int a = 0; a < 8; a++ )
		{
			double dAng = (6.2831853 * (double)a) / 8.0;
			int iCX = iAnchorX + (int)(std::cos( dAng ) * (double)iRad);
			int iCZ = iAnchorZ + (int)(std::sin( dAng ) * (double)iRad);
			if ( TestDistrict( iCX, iCZ, iTestY ) )
			{
				outX = iCX;
				outY = iTestY;
				outZ = iCZ;
				return TRUE;
			}
		}
	}

	return FALSE;
}

int CBotServerHandler::GetZoneRecommendedLevel( int iMapID, int iPlayerLv )
{
	switch ( iMapID )
	{
		case MAPID_GardenOfFreedom:
		case MAPID_RoadToTheWind:
			return 6;
		case MAPID_BambooForest:
		case MAPID_ValleyOfTranquility:
			return 12;
		case MAPID_LandOfDusk:
			return 18;
		case MAPID_ForestOfSpirits:
			return 24;
		case MAPID_NaviskoTown:
			return 55;
		case MAPID_Eura:
			return 70;
		case MAPID_Atlantis:
			return 80;
		case MAPID_BattleTown:
			return 90;
		case MAPID_RicartenTown:
		case MAPID_PillaiTown:
			return 20 + (rand() % 55);
		default:
			return iPlayerLv > 10 ? iPlayerLv : 15;
	}
}

BOOL CBotServerHandler::FindWalkableRawSpot( int iMapID, int iRefY, int iAnchorX, int iAnchorZ, int & outX, int & outY, int & outZ, int iMaxHeightDiff ) const
{
	outX = iAnchorX;
	outY = iRefY;
	outZ = iAnchorZ;

	if ( iMapID < 0 || iMapID >= NUM_MAPS || !MAPSDATA || !(MAPSDATA + iMapID)->pcStage )
		return FALSE;

	Map * pcMap = MAPSDATA + iMapID;
	auto TestSpot = [&]( int iCX, int iCZ, int & iResY ) -> BOOL
	{
		int iH = pcMap->pcStage->GetHighestPoint( iCX, iCZ );
		if ( iH == (-32767) )
			return FALSE;
		if ( iRefY != 0 && abs( iH - iRefY ) > iMaxHeightDiff )
			return FALSE;
		iResY = iH;
		return TRUE;
	};

	int iTestY = iRefY;
	if ( TestSpot( iAnchorX, iAnchorZ, iTestY ) )
	{
		outX = iAnchorX;
		outY = iTestY;
		outZ = iAnchorZ;
		return TRUE;
	}

	static const int k_aiRadii[] = { 8000, 16000, 28000 };
	for ( int r = 0; r < _countof( k_aiRadii ); r++ )
	{
		int iRad = k_aiRadii[r];
		for ( int a = 0; a < 8; a++ )
		{
			double dAng = (6.2831853 * (double)a) / 8.0;
			int iCX = iAnchorX + (int)(std::cos( dAng ) * (double)iRad);
			int iCZ = iAnchorZ + (int)(std::sin( dAng ) * (double)iRad);
			if ( TestSpot( iCX, iCZ, iTestY ) )
			{
				outX = iCX;
				outY = iTestY;
				outZ = iCZ;
				return TRUE;
			}
		}
	}

	return FALSE;
}

BOOL CBotServerHandler::HasPermanentPriestessNear( int iMapID, int iX, int iZ, double dRadius ) const
{
	double dRadSq = dRadius * dRadius;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		const SBotServer * p = &sBotData[i];
		if ( !p->bValid || !p->bPermanent )
			continue;
		if ( p->iHomeMapID != iMapID && p->iMapID != iMapID )
			continue;
		double dDX = (double)(p->iHomeX - iX);
		double dDZ = (double)(p->iHomeZ - iZ);
		if ( (dDX * dDX + dDZ * dDZ) <= dRadSq )
			return TRUE;
	}
	return FALSE;
}

int CBotServerHandler::CountPermanentPriestessesInMap( int iMapID ) const
{
	int iCount = 0;
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		const SBotServer * p = &sBotData[i];
		if ( p->bValid && p->bPermanent && p->iHomeMapID == iMapID )
			iCount++;
	}
	return iCount;
}

void CBotServerHandler::SpawnPermanentPriestess( int iMapID, int iX, int iY, int iZ, int iLevel, const char * pszBaseName )
{
	if ( !pszBaseName || pszBaseName[0] == '\0' )
		return;

	char szName[32];
	STRINGCOPY( szName, pszBaseName );
	if ( FindBotByName( szName ) != NULL )
		STRINGFORMAT( szName, "%s_%d", pszBaseName, iMapID );
	int iSuffix = 2;
	while ( FindBotByName( szName ) != NULL && iSuffix <= 20 )
	{
		STRINGFORMAT( szName, "%s_%d_%d", pszBaseName, iMapID, iSuffix );
		iSuffix++;
	}

	int iLv = iLevel > 0 ? iLevel : 1;
	if ( !CreateBotPreset( szName, CHARACTERCLASS_Priestess, iLv, iX, iY, iZ, iMapID, 0, BOTMODE_AFK, NULL ) )
		return;

	SBotServer * p = FindBotByName( szName );
	if ( p )
	{
		p->bPermanent = TRUE;
		p->bAutoSpawned = FALSE;
		p->iHomeMapID = iMapID;
		p->iHomeX = p->iX;
		p->iHomeY = p->iY;
		p->iHomeZ = p->iZ;
		p->iGearTier = BOTGEAR_Medium;
		EquipBotGear( p, BOTGEAR_Medium );
		if ( p->sCharInfo.iClass == CHARACTERCLASS_Priestess )
		{
			STRINGCOPY( p->szTitle, k_pszEternalFlameTitle );
			p->sTitleRarity = 5; // Orange flame color (UIMessageBallon.cpp)
		}
		else
		{
			p->szTitle[0] = '\0';
			p->sTitleRarity = 0;
		}
		p->sPlayerAuraId = 0; // Keep 0 so towns stay smooth without particle lag
		p->dwNextEffectSyncTime = TICKCOUNT + 400;
		p->dwNextDialogTime = TICKCOUNT + 3000;
		p->dwNextLevelSyncTime = TICKCOUNT + 2000;
		p->bWasNearDialog = FALSE;
		p->dwNextHealTime = TICKCOUNT + 1000;
		p->sAngleY = 0;
	}
}

void CBotServerHandler::EnsurePermanentPriestessesForMap( int iMapID, int iPlayerX, int iPlayerY, int iPlayerZ, int iBaseLv )
{
	if ( iMapID < 0 || iMapID >= 72 )
		return;

	int iMaxPerMap = (iMapID == MAPID_RicartenTown || iMapID == MAPID_NaviskoTown || iMapID == MAPID_LandOfChaos) ? 3 : 2;
	int iCurrent = CountPermanentPriestessesInMap( iMapID );
	if ( iCurrent >= iMaxPerMap )
	{
		baPriestessSpawned[iMapID] = TRUE;
		return;
	}

	int iLv = iBaseLv > 0 ? iBaseLv : 1;

	// 1) Spawn at real MapGame.cpp town/exit/TP anchors for this map
	for ( int k = 0; k < _countof( k_asPriestessAnchors ) && iCurrent < iMaxPerMap; k++ )
	{
		const SPriestessAnchor & anc = k_asPriestessAnchors[k];
		if ( anc.iMapID != iMapID )
			continue;

		int iAX = anc.bAlreadyShifted ? anc.iX : (anc.iX << 8);
		int iAZ = anc.bAlreadyShifted ? anc.iZ : (anc.iZ << 8);
		int iOffX = iAX + 24000;
		int iOffZ = iAZ + 22000;

		if ( HasPermanentPriestessNear( iMapID, iOffX, iOffZ, 75000.0 ) )
			continue;

		int iSX = iOffX, iSY = iPlayerY, iSZ = iOffZ;
		if ( !FindWalkableRawSpot( iMapID, IsTownMap( iMapID ) ? 0 : iPlayerY, iOffX, iOffZ, iSX, iSY, iSZ, 0x9000 ) )
			continue;

		SpawnPermanentPriestess( iMapID, iSX, iSY, iSZ, iLv, anc.pszName );
		iCurrent++;
	}

	// 2) Guarantee one Priestess near the player's entry point (town gate, TP, or dungeon entrance)
	if ( iCurrent < iMaxPerMap && !HasPermanentPriestessNear( iMapID, iPlayerX, iPlayerZ, 120000.0 ) )
	{
		int iSX = iPlayerX, iSY = iPlayerY, iSZ = iPlayerZ;
		FindWalkableSpot( iMapID, iPlayerX, iPlayerY, iPlayerZ, iPlayerX + 14000, iPlayerZ + 10000, iSX, iSY, iSZ, 0x2800 );
		SpawnPermanentPriestess( iMapID, iSX, iSY, iSZ, iLv, "Aurelia" );
	}

	baPriestessSpawned[iMapID] = TRUE;
}

void CBotServerHandler::ProcessPendingTownSpawns( DWORD dwNow )
{
	if ( iPendingTownMapID < 0 || dwNow < dwNextTownSpawnTick )
		return;

	dwNextTownSpawnTick = dwNow + 180;

	int iMapID = iPendingTownMapID;
	int iX = iPendingTownX;
	int iY = iPendingTownY;
	int iZ = iPendingTownZ;
	int iBaseLv = iPendingTownBaseLv;

	struct SDistrict { int iAX; int iAZ; };
	SDistrict aDistricts[6];
	int iDistrictCount = 0;

	if ( iMapID == MAPID_RicartenTown )
	{
		aDistricts[0].iAX = iX;      aDistricts[0].iAZ = iZ;
		aDistricts[1].iAX = -51993;  aDistricts[1].iAZ = -4493732;
		aDistricts[2].iAX = -135000; aDistricts[2].iAZ = -4485000;
		aDistricts[3].iAX = 35000;   aDistricts[3].iAZ = -4485000;
		aDistricts[4].iAX = -52000;  aDistricts[4].iAZ = -4375000;
		aDistricts[5].iAX = -52000;  aDistricts[5].iAZ = -4590000;
		iDistrictCount = 6;
	}
	else
	{
		aDistricts[0].iAX = iX;         aDistricts[0].iAZ = iZ;
		aDistricts[1].iAX = iX + 85000; aDistricts[1].iAZ = iZ + 15000;
		aDistricts[2].iAX = iX - 85000; aDistricts[2].iAZ = iZ - 15000;
		aDistricts[3].iAX = iX + 15000; aDistricts[3].iAZ = iZ + 85000;
		aDistricts[4].iAX = iX - 15000; aDistricts[4].iAZ = iZ - 85000;
		iDistrictCount = 5;
	}

	// Spawn at most 2 town bots per batch to avoid server & client frame spikes
	int iSpawnedThisTick = 0;
	while ( iPendingTownIdx < iPendingTownLimit && iSpawnedThisTick < 2 )
	{
		int k = iPendingTownIdx++;
		const STownBotSpec & spec = k_asRicartenBots[k];
		int iDistIdx = spec.iDistrict % iDistrictCount;
		int iAX = aDistricts[iDistIdx].iAX + spec.iOX;
		int iAZ = aDistricts[iDistIdx].iAZ + spec.iOZ;

		int iSX = iX, iSY = iY, iSZ = iZ;
		BOOL bSpotOK = FALSE;
		if ( iDistIdx == 0 )
			bSpotOK = FindWalkableSpot( iMapID, iX, iY, iZ, iAX, iAZ, iSX, iSY, iSZ, 0x2800 );
		else
			bSpotOK = FindWalkableDistrictSpot( iMapID, iY, iAX, iAZ, iSX, iSY, iSZ );

		if ( !bSpotOK && iDistIdx != 0 )
			continue;

		char szName[32];
		STRINGCOPY( szName, spec.pszName );
		if ( FindBotByName( szName ) != NULL )
			STRINGFORMAT( szName, "%s_%d", spec.pszName, iMapID );

		EBotMode eMode = (spec.iMode == 1) ? BOTMODE_Shop : ((spec.iMode == 2) ? BOTMODE_AFK : BOTMODE_IdleRoam);
		int iLv = (spec.iMode == 0) ? GetZoneRecommendedLevel( iMapID, iBaseLv ) : spec.iLv;

		if ( CreateBotPreset( szName, spec.eClass, iLv, iSX, iSY, iSZ, iMapID, spec.iRadius, eMode, spec.pszTitle ) )
		{
			SBotServer * p = FindBotByName( szName );
			if ( p )
			{
				p->bAutoSpawned = TRUE;
				p->sAngleY = ComputePTAngle( aDistricts[iDistIdx].iAX - iSX, aDistricts[iDistIdx].iAZ - iSZ );
				if ( eMode == BOTMODE_IdleRoam )
				{
					p->dwNextMoveTime = dwNow + 800 + ((k % 6) * 550);
					p->dwNextChatTime = dwNow + 20000 + (rand() % 45000);
				}
				else if ( eMode == BOTMODE_Shop )
				{
					SetupDefaultShopItems( p, spec.iPreset );
					p->dwNextShopSignTime = dwNow + 2500 + (iPendingTownShopIdx * 450);
					iPendingTownShopIdx++;
				}
			}
		}
		iSpawnedThisTick++;
	}

	if ( iPendingTownIdx >= iPendingTownLimit )
		iPendingTownMapID = -1;
}

void CBotServerHandler::PopulateWorldForPlayers( DWORD dwNow )
{
	if ( !bAutoWorldEnabled || dwNow < dwNextAutoPopulateTime )
		return;

	dwNextAutoPopulateTime = dwNow + 2500;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( !pcUser || !pcUser->pcUserData || !pcUser->pcUserData->iID || !pcUser->IsValidAndInGame() )
			continue;

		int iMapID = pcUser->pcUserData->iMapID;
		if ( iMapID < 0 || iMapID >= 64 )
			continue;

		BOOL bIsTown = IsTownMap( iMapID );
		int iX = pcUser->pcUserData->sPosition.iX;
		int iY = pcUser->pcUserData->sPosition.iY;
		int iZ = pcUser->pcUserData->sPosition.iZ;

		// Always ensure permanent Bearer of Eternal Flame Priestess exists near town/exit/combat TP
		if ( IsValidMapPosition( iMapID, iX, iY, iZ ) && !baPriestessSpawned[iMapID] )
		{
			int iPriestLv = pcUser->pcUserData->sCharacterData.iLevel > 0 ? pcUser->pcUserData->sCharacterData.iLevel : 1;
			EnsurePermanentPriestessesForMap( iMapID, iX, iY, iZ, iPriestLv );
		}

		if ( baMapPopulated[iMapID] )
		{
			// If a town ended up completely empty (e.g. previous bad spawn), allow re-populating
			if ( !bIsTown || iPendingTownMapID == iMapID || CountBotsInMap( iMapID, TRUE ) > 0 )
				continue;
		}

		// Wait until client has synced a real position inside this map (never spawn at 0,0,0 or old map coords)
		if ( !IsValidMapPosition( iMapID, iX, iY, iZ ) )
			continue;

		baMapPopulated[iMapID] = TRUE;

		int iBaseLv = GetZoneRecommendedLevel( iMapID, pcUser->pcUserData->sCharacterData.iLevel );

		if ( bIsTown )
		{
			// Queue town bots to stream in 2 per tick so approaching cities never drops FPS
			if ( iPendingTownMapID < 0 )
			{
				iPendingTownMapID = iMapID;
				iPendingTownIdx = 0;
				iPendingTownLimit = (iMapID == MAPID_RicartenTown) ? _countof( k_asRicartenBots ) :
					((iMapID == MAPID_PillaiTown || iMapID == MAPID_NaviskoTown) ? 18 : 14);
				iPendingTownX = iX;
				iPendingTownY = iY;
				iPendingTownZ = iZ;
				iPendingTownBaseLv = iBaseLv;
				iPendingTownShopIdx = 0;
				dwNextTownSpawnTick = dwNow;
			}
			else
			{
				baMapPopulated[iMapID] = FALSE;
			}
		}
		else
		{
			static const int k_aiGroupSizes[] = { 1, 2, 3, MAX_PARTY_MEMBERS };
			static const ECharacterClass k_aeClasses[] =
			{
				CHARACTERCLASS_Knight, CHARACTERCLASS_Archer, CHARACTERCLASS_Priestess,
				CHARACTERCLASS_Fighter, CHARACTERCLASS_Magician, CHARACTERCLASS_Pikeman,
				CHARACTERCLASS_Atalanta, CHARACTERCLASS_Assassin, CHARACTERCLASS_Shaman, CHARACTERCLASS_Mechanician
			};
			static const char * k_aszNames[] =
			{
				"Ares", "Lyra", "Sera", "Kael", "Vex", "Drako", "Nyx", "Thorn", "Maya", "Zed"
			};

			int iGroupSize = k_aiGroupSizes[rand() % _countof( k_aiGroupSizes )];
			int iGroupID = iNextGroupID++;

			for ( int k = 0; k < iGroupSize; k++ )
			{
				char szName[32];
				ECharacterClass eCls = k_aeClasses[(k + (rand() % 3)) % _countof( k_aeClasses )];
				STRINGFORMAT( szName, "%s_%d_%d", k_aszNames[k % _countof( k_aszNames )], iMapID, k + 1 );

				double dAng = (6.2831853 * (double)k) / (double)iGroupSize;
				int iSX = iX, iSY = iY, iSZ = iZ;
				FindWalkableSpot( iMapID, iX, iY, iZ, iX + (int)(std::cos( dAng ) * 22000.0), iZ + (int)(std::sin( dAng ) * 22000.0), iSX, iSY, iSZ );
				int iLv = iBaseLv + (rand() % 3);

				if ( CreateBotPreset( szName, eCls, iLv, iSX, iSY, iSZ, iMapID, 50000, BOTMODE_Hunter ) )
				{
					SBotServer * p = FindBotByName( szName );
					if ( p )
					{
						p->bAutoSpawned = TRUE;
						p->iGroupID = iGroupID;
						p->iGroupSlot = k;
					}
				}
			}
		}
	}
}

void CBotServerHandler::AssignSquadGroup( int iGroupID, const char * pszLeader, const char * pszMember1, const char * pszMember2 )
{
	const char * apszNames[3] = { pszLeader, pszMember1, pszMember2 };
	for ( int k = 0; k < 3; k++ )
	{
		SBotServer * p = FindBotByName( apszNames[k] );
		if ( p )
		{
			p->iGroupID = iGroupID;
			p->iGroupSlot = k;
		}
	}
}

void CBotServerHandler::SetAutoWorldEnabled( BOOL bEnabled )
{
	bAutoWorldEnabled = bEnabled;
	if ( bEnabled )
	{
		ZeroMemory( baMapPopulated, sizeof( baMapPopulated ) );
		dwNextAutoPopulateTime = 0;
	}
}

void CBotServerHandler::UpdatePermanentPriestessProximity( SBotServer * psBotData, DWORD dwNow )
{
	if ( !psBotData || !psBotData->bPermanent || psBotData->eMode != BOTMODE_AFK || psBotData->dwOwnerID != 0 )
		return;
	if ( psBotData->sCharInfo.iClass != CHARACTERCLASS_Priestess )
	{
		SanitizeBotTitle( psBotData );
		return;
	}

	User * pcClosest = NULL;
	double dBestDistSq = 1e30;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcU = USERDATATOUSER( &USERSDATA[j] );
		if ( !pcU || !pcU->pcUserData || !pcU->pcUserData->iID || !pcU->IsValidAndInGame() )
			continue;
		if ( pcU->pcUserData->iMapID != psBotData->iMapID )
			continue;
		double dDX = (double)(pcU->pcUserData->sPosition.iX - psBotData->iX);
		double dDZ = (double)(pcU->pcUserData->sPosition.iZ - psBotData->iZ);
		double dDistSq = dDX * dDX + dDZ * dDZ;
		if ( dDistSq < dBestDistSq )
		{
			dBestDistSq = dDistSq;
			pcClosest = pcU;
		}
	}

	if ( !pcClosest || dBestDistSq > (115000.0 * 115000.0) )
	{
		psBotData->bWasNearDialog = FALSE;
		return;
	}

	// Sync level & unlocked rank/tier to match the nearby real player
	int iPlayerLv = pcClosest->pcUserData->sCharacterData.iLevel;
	if ( iPlayerLv > 0 && dwNow >= psBotData->dwNextLevelSyncTime && psBotData->sCharInfo.iLevel != iPlayerLv )
	{
		psBotData->dwNextLevelSyncTime = dwNow + 3000;
		ApplyBotLevelAndRank( psBotData, iPlayerLv, TRUE, TRUE );
	}

	// English proximity dialogues while waiting outside a party
	if ( dBestDistSq <= (95000.0 * 95000.0) )
	{
		if ( !psBotData->bWasNearDialog || dwNow >= psBotData->dwNextDialogTime )
		{
			psBotData->bWasNearDialog = TRUE;
			psBotData->dwNextDialogTime = dwNow + 22000 + (rand() % 14000);
			STRINGCOPY( psBotData->szTextSay, k_aszBearerDialogLines[rand() % k_iBearerDialogLineCount] );
			psBotData->bSay = TRUE;
		}
	}
}

BOOL CBotServerHandler::SetBotGear( User * pcUser, const char * pszTier, const char * pszTarget )
{
	if ( !pcUser || !pcUser->pcUserData )
		return FALSE;

	if ( !pszTier || pszTier[0] == '\0' )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Gear actual por defecto: %s. Uso: /BotGear <low|med|high> [party|all|default|<nombre>]", GetGearTierName( (EBotGearTier)iDefaultGearTier ) );
		return TRUE;
	}

	EBotGearTier eTier = BOTGEAR_Medium;
	if ( STRINGCOMPAREI( pszTier, "low" ) || STRINGCOMPAREI( pszTier, "bajo" ) || STRINGCOMPAREI( pszTier, "starter" ) || STRINGCOMPAREI( pszTier, "1" ) )
		eTier = BOTGEAR_Low;
	else if ( STRINGCOMPAREI( pszTier, "med" ) || STRINGCOMPAREI( pszTier, "medium" ) || STRINGCOMPAREI( pszTier, "medio" ) || STRINGCOMPAREI( pszTier, "normal" ) || STRINGCOMPAREI( pszTier, "2" ) )
		eTier = BOTGEAR_Medium;
	else if ( STRINGCOMPAREI( pszTier, "high" ) || STRINGCOMPAREI( pszTier, "alto" ) || STRINGCOMPAREI( pszTier, "elite" ) || STRINGCOMPAREI( pszTier, "3" ) )
		eTier = BOTGEAR_High;
	else
	{
		CHATSERVER->SendChat( pcUser, CHATCOLOR_Error, "> Uso: /BotGear <low|med|high> [party|all|default|<nombre>]" );
		return FALSE;
	}

	const char * pszMode = (pszTarget && pszTarget[0] != '\0') ? pszTarget : "party";
	int iUpdated = 0;

	if ( STRINGCOMPAREI( pszMode, "default" ) )
	{
		iDefaultGearTier = (int)eTier;
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Equipo por defecto de nuevos bots cambiado a: %s", GetGearTierName( eTier ) );
		return TRUE;
	}

	if ( STRINGCOMPAREI( pszMode, "all" ) || STRINGCOMPAREI( pszMode, "todos" ) )
	{
		iDefaultGearTier = (int)eTier;
		for ( int i = 0; i < _MAX_BOTSERVER; i++ )
		{
			SBotServer * p = &sBotData[i];
			if ( p->bValid )
			{
				EquipBotGear( p, eTier );
				BroadcastBotUnitInfo( p );
				iUpdated++;
			}
		}
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Equipo de %d bot(s) y preset por defecto ajustado a: %s", iUpdated, GetGearTierName( eTier ) );
		return TRUE;
	}

	if ( STRINGCOMPAREI( pszMode, "party" ) )
	{
		DWORD dwUserID = (DWORD)pcUser->pcUserData->iID;
		for ( int i = 0; i < _MAX_BOTSERVER; i++ )
		{
			SBotServer * p = &sBotData[i];
			if ( p->bValid && p->eMode == BOTMODE_Companion && p->dwOwnerID == dwUserID )
			{
				EquipBotGear( p, eTier );
				BroadcastBotUnitInfo( p );
				iUpdated++;
			}
		}
		if ( iUpdated == 0 )
		{
			// Fallback: update nearby permanent Priestesses so solo testing works effortlessly
			for ( int i = 0; i < _MAX_BOTSERVER; i++ )
			{
				SBotServer * p = &sBotData[i];
				if ( !p->bValid || !p->bPermanent || p->iMapID != pcUser->pcUserData->iMapID )
					continue;
				double dDX = (double)(pcUser->pcUserData->sPosition.iX - p->iX);
				double dDZ = (double)(pcUser->pcUserData->sPosition.iZ - p->iZ);
				if ( (dDX * dDX + dDZ * dDZ) <= (150000.0 * 150000.0) )
				{
					EquipBotGear( p, eTier );
					BroadcastBotUnitInfo( p );
					iUpdated++;
				}
			}
		}
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Equipo de %d bot(s) ajustado a: %s", iUpdated, GetGearTierName( eTier ) );
		return TRUE;
	}

	SBotServer * pBot = FindBotByName( pszMode );
	if ( !pBot )
	{
		CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Error, "> Bot '%s' no encontrado.", pszMode );
		return FALSE;
	}
	EquipBotGear( pBot, eTier );
	BroadcastBotUnitInfo( pBot );
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> Equipo de %s ajustado a: %s", pBot->sCharInfo.szName, GetGearTierName( eTier ) );
	return TRUE;
}

void CBotServerHandler::Tick()
{
	if ( LOGIN_SERVER )
		return;

	DWORD dwNow = TICKCOUNT;

	PopulateWorldForPlayers( dwNow );
	ProcessPendingTownSpawns( dwNow );

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psBotData->bValid && psBotData->dwTime < dwNow )
		{
			// Sleep auto-spawned bots when no player is currently in their map (saves CPU & network)
			if ( psBotData->bAutoSpawned && psBotData->eMode != BOTMODE_Companion && !HasPlayerInMap( psBotData->iMapID ) )
			{
				psBotData->dwTime = dwNow + 2000;
				psBotData->dwLastMoveTick = dwNow;
				continue;
			}

			DWORD dwDeltaMs = psBotData->dwLastMoveTick ? (dwNow - psBotData->dwLastMoveTick) : 16;
			if ( dwDeltaMs < 1 )   dwDeltaMs = 16;
			if ( dwDeltaMs > 120 ) dwDeltaMs = 120;
			psBotData->dwLastMoveTick = dwNow;

			psBotData->iPrevX = psBotData->iX;
			psBotData->iPrevY = psBotData->iY;
			psBotData->iPrevZ = psBotData->iZ;

			if ( psBotData->bAutoAI )
			{
				switch ( psBotData->eMode )
				{
					case BOTMODE_Shop:
						UpdateShopAI( psBotData, dwNow );
						break;
					case BOTMODE_AFK:
						psBotData->bMoving = FALSE;
						psBotData->bRunning = FALSE;
						psBotData->bAttacking = FALSE;
						psBotData->dwSkillAnimUntil = 0;
						psBotData->sActiveSkillCode = -1;
						psBotData->dwAttackTargetSerial = 0;
						UpdatePermanentPriestessProximity( psBotData, dwNow );
						break;
					case BOTMODE_Hunter:
						UpdateHunterAI( psBotData, dwNow, dwDeltaMs );
						break;
					case BOTMODE_Leaving:
						UpdateLeavingAI( psBotData, dwNow, dwDeltaMs );
						if ( !psBotData->bValid )
							continue;
						break;
					case BOTMODE_Companion:
						UpdateCompanionAI( psBotData, dwNow, dwDeltaMs );
						break;
					default:
						UpdateRoamAI( psBotData, dwNow, dwDeltaMs );
						break;
				}
			}

			BOOL bNearPlayer = FALSE;
			for ( int j = 0; j < PLAYERS_MAX; j++ )
			{
				User * pcU = USERDATATOUSER( &USERSDATA[j] );
				if ( !pcU || !pcU->pcUserData || !pcU->pcUserData->iID || !pcU->IsValidAndInGame() )
					continue;
				if ( pcU->pcUserData->iMapID != psBotData->iMapID )
					continue;
				double dDX = (double)(pcU->pcUserData->sPosition.iX - psBotData->iX);
				double dDZ = (double)(pcU->pcUserData->sPosition.iZ - psBotData->iZ);
				if ( (dDX * dDX + dDZ * dDZ) <= (280000.0 * 280000.0) )
				{
					bNearPlayer = TRUE;
					break;
				}
			}

			BOOL bIsCompanion = (psBotData->eMode == BOTMODE_Companion);
			if ( psBotData->eMode == BOTMODE_Shop || psBotData->eMode == BOTMODE_AFK )
				psBotData->dwTime = dwNow + (bNearPlayer ? (psBotData->bPermanent ? 250 : 350) : 1400);
			else if ( psBotData->eMode == BOTMODE_IdleRoam && !bNearPlayer )
				psBotData->dwTime = dwNow + 450;
			else
				psBotData->dwTime = dwNow + 16;

			if ( !bNearPlayer && !bIsCompanion )
			{
				psBotData->bWasNearPlayer = FALSE;
			}
			else if ( bIsCompanion || psBotData->bWasNearPlayer )
			{
				psBotData->bWasNearPlayer = TRUE;
				psBotData->dwLastNetSyncTime = dwNow;
				SendBotStatusToNearby( psBotData, dwNow );
			}
			else if ( dwNow >= dwNextNearRevealTime )
			{
				// Stagger newly-visible bots (max 1 every 160ms) so approaching cities never drops FPS
				psBotData->bWasNearPlayer = TRUE;
				dwNextNearRevealTime = dwNow + 160;
				psBotData->dwLastNetSyncTime = dwNow;
				SendBotStatusToNearby( psBotData, dwNow );
			}
		}
	}

	SyncAllBotParties( dwNow );
}
