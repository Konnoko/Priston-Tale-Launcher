#include "stdafx.h"
#include "BotServerHandler.h"
#include <cmath>

namespace
{
	static const char * k_aszBotChatLines[] =
	{
		"Busco party para levelear!",
		"Alguien vende botas buenas?",
		"Ricarten esta vivo hoy!",
		"Suerte con los drops!",
		"Vamos a navisko en un rato?",
		"Compro jera y sheltoms!",
		"GG!",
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


CBotServerHandler::CBotServerHandler()
{
	ZeroMemory( &sBotData, sizeof( SBotServer ) * _MAX_BOTSERVER );
	ZeroMemory( baMapPopulated, sizeof( baMapPopulated ) );
	bAutoWorldEnabled = TRUE;
	dwNextAutoPopulateTime = 0;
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

BOOL CBotServerHandler::Inside( int iX, int iZ )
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

void CBotServerHandler::SetupPresetCharacter( SBotServer * psBotData, const char * pszCharName, ECharacterClass eClass, int iLevel )
{
	ZeroMemory( &psBotData->sCharInfo, sizeof( CharacterData ) );

	STRINGCOPY( psBotData->sCharInfo.szName, pszCharName );
	psBotData->sCharInfo.iType = CHARACTERTYPE_Player;
	psBotData->sCharInfo.iClass = eClass;
	psBotData->sCharInfo.iLevel = iLevel > 0 ? iLevel : 60;
	psBotData->sCharInfo.iShadowSize = 1;
	psBotData->sCharInfo.iMovementSpeed = 12;
	psBotData->sCharInfo.iAttackSpeed = 6;
	psBotData->sCharInfo.iMinDamage = 6 + (psBotData->sCharInfo.iLevel * 2);
	psBotData->sCharInfo.iMaxDamage = 14 + (psBotData->sCharInfo.iLevel * 3);
	psBotData->sCharInfo.sHP.sCur = 200 + (psBotData->sCharInfo.iLevel * 18);
	psBotData->sCharInfo.sHP.sMax = psBotData->sCharInfo.sHP.sCur;
	psBotData->sCharInfo.sMP.sCur = 300;
	psBotData->sCharInfo.sMP.sMax = 300;
	psBotData->sCharInfo.sSP.sCur = 300;
	psBotData->sCharInfo.sSP.sMax = 300;

	const char * pszPrefix = "Cb";
	const char * pszHead = "char\\tmABCD\\Tmh-B01.inf";

	switch ( eClass )
	{
		case CHARACTERCLASS_Fighter:
			pszPrefix = "Cb";
			pszHead = "char\\tmABCD\\Tmh-B01.inf";
			break;
		case CHARACTERCLASS_Mechanician:
			pszPrefix = "Ca";
			pszHead = "char\\tmABCD\\Tmh-A01.inf";
			break;
		case CHARACTERCLASS_Archer:
			pszPrefix = "Cd";
			pszHead = "char\\tmABCD\\Tfh-D01.inf";
			break;
		case CHARACTERCLASS_Pikeman:
			pszPrefix = "Cc";
			pszHead = "char\\tmABCD\\Tmh-C01.inf";
			break;
		case CHARACTERCLASS_Atalanta:
			pszPrefix = "Cmb";
			pszHead = "char\\tmABCD\\Mfh-B01.inf";
			break;
		case CHARACTERCLASS_Knight:
			pszPrefix = "Cma";
			pszHead = "char\\tmABCD\\Mmh-A01.inf";
			break;
		case CHARACTERCLASS_Magician:
			pszPrefix = "Cmd";
			pszHead = "char\\tmABCD\\Mmh-D01.inf";
			break;
		case CHARACTERCLASS_Priestess:
			pszPrefix = "Cmc";
			pszHead = "char\\tmABCD\\Mfh-C01.inf";
			break;
		case CHARACTERCLASS_Assassin:
			pszPrefix = "Ce";
			pszHead = "char\\tmABCD\\Tfh-E01.inf";
			break;
		case CHARACTERCLASS_Shaman:
			pszPrefix = "Cme";
			pszHead = "char\\tmABCD\\Mmh-E01.inf";
			break;
		default:
			break;
	}

	const char * pszTier = "001";
	if ( psBotData->sCharInfo.iLevel >= 65 )      pszTier = "012";
	else if ( psBotData->sCharInfo.iLevel >= 40 ) pszTier = "008";
	else if ( psBotData->sCharInfo.iLevel >= 20 ) pszTier = "004";

	STRINGFORMAT( psBotData->sCharInfo.Player.szBodyModel, "char\\tmABCD\\%s%s.ini", pszPrefix, pszTier );
	STRINGCOPY( psBotData->sCharInfo.Player.szHeadModel, pszHead );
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

void CBotServerHandler::SetupDefaultShopItems( SBotServer * psBotData )
{
	ZeroMemory( psBotData->saShopItems, sizeof( psBotData->saShopItems ) );

	psBotData->saShopItems[0] = { TRUE, ITEMID_Jera,          "Jera",           150000, 10 };
	psBotData->saShopItems[1] = { TRUE, ITEMID_Devine,        "Devine Sheltom", 200000,  5 };
	psBotData->saShopItems[2] = { TRUE, ITEMID_Celesto,       "Celesto",        350000,  5 };
	psBotData->saShopItems[3] = { TRUE, ITEMID_Mirage,        "Mirage",         500000,  3 };
	psBotData->saShopItems[4] = { TRUE, ITEMID_DevineForce,   "Devine Force",   120000,  8 };
	psBotData->saShopItems[5] = { TRUE, ITEMID_CelestoForce,  "Celesto Force",  220000,  8 };
	psBotData->saShopItems[6] = { TRUE, ITEMID_MirageForce,   "Mirage Force",   320000,  5 };
	psBotData->saShopItems[7] = { TRUE, ITEMID_TeleportCore,  "Teleport Core",   50000, 20 };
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

void CBotServerHandler::UpdateRoamAI( SBotServer * psBotData, DWORD dwNow )
{
	psBotData->bAttacking = FALSE;

	if ( !psBotData->bMoving )
	{
		if ( dwNow >= psBotData->dwNextMoveTime )
		{
			int iRadius = psBotData->iRoamRadius > 0 ? psBotData->iRoamRadius : 45000;
			int iOffsetX = (rand() % (iRadius * 2 + 1)) - iRadius;
			int iOffsetZ = (rand() % (iRadius * 2 + 1)) - iRadius;
			psBotData->iTargetX = psBotData->iHomeX + iOffsetX;
			psBotData->iTargetY = psBotData->iHomeY;
			psBotData->iTargetZ = psBotData->iHomeZ + iOffsetZ;
			psBotData->bMoving = TRUE;
			psBotData->bRunning = (rand() % 3) != 0;
		}
	}
	else
	{
		int iDeltaX = psBotData->iTargetX - psBotData->iX;
		int iDeltaZ = psBotData->iTargetZ - psBotData->iZ;
		double dDist = std::sqrt( (double)iDeltaX * (double)iDeltaX + (double)iDeltaZ * (double)iDeltaZ );
		// Real PT world-unit step per 33ms tick (30 updates/sec => smooth walking/running with minimal Idle fallback)
		int iStep = psBotData->bRunning ? 380 : 220;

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
		psBotData->dwNextShopSignTime = dwNow + 4000;
		for ( int j = 0; j < PLAYERS_MAX; j++ )
		{
			User * pcUser = USERDATATOUSER( &USERSDATA[j] );
			if ( pcUser && pcUser->pcUserData && pcUser->pcUserData->iID && pcUser->IsValidAndInGame() )
			{
				if ( pcUser->pcUserData->iMapID == psBotData->iMapID )
				{
					CHATSERVER->SendPersonalShopChat( pcUser->pcUserData, psBotData->dwObjectID, "%s", psBotData->szShopTitle );
				}
			}
		}
	}
}

void CBotServerHandler::UpdateHunterAI( SBotServer * psBotData, DWORD dwNow )
{
	// Keep attack animation active for the full swing duration
	if ( dwNow < psBotData->dwAttackAnimUntil )
	{
		psBotData->bAttacking = TRUE;
		psBotData->bMoving = FALSE;
		psBotData->bRunning = FALSE;
		return;
	}
	psBotData->bAttacking = FALSE;

	UnitData * pcTarget = NULL;

	// Re-validate current target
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
		UpdateRoamAI( psBotData, dwNow );
		return;
	}

	int iDeltaX = pcTarget->sPosition.iX - psBotData->iX;
	int iDeltaZ = pcTarget->sPosition.iZ - psBotData->iZ;
	double dDist = std::sqrt( (double)iDeltaX * (double)iDeltaX + (double)iDeltaZ * (double)iDeltaZ );
	int iAttackRange = IsRangedClass( psBotData->sCharInfo.iClass ) ? 18000 : 7500;

	psBotData->sAngleY = ComputePTAngle( iDeltaX, iDeltaZ );

	if ( dDist > (double)iAttackRange )
	{
		int iStep = 400;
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
			psBotData->dwNextAttackTime = dwNow + 1200 + (rand() % 350);
			psBotData->dwAttackAnimUntil = dwNow + 650;
			psBotData->bAttacking = TRUE;
			psBotData->sAttackSeq++;

			int iMin = psBotData->sCharInfo.iMinDamage;
			int iMax = psBotData->sCharInfo.iMaxDamage;
			int iDmg = iMin + (iMax > iMin ? (rand() % (iMax - iMin + 1)) : 0);
			if ( iDmg < 1 ) iDmg = 1;

			// Turn the monster toward the bot and interrupt player focus so combat feels interactive
			pcTarget->sAngle.iY = ComputePTAngle( psBotData->iX - pcTarget->sPosition.iX, psBotData->iZ - pcTarget->sPosition.iZ );
			pcTarget->pcTarget = NULL;

			// Assign a nearby player UserData so CheckHealthStatusAfterDamageReceived / HandleKill handles real death, drops, XP, and damage numbers
			UserData * pcCredit = NULL;
			if ( psBotData->dwOwnerID )
				pcCredit = USERSERVER->GetUserdata( psBotData->dwOwnerID );
			if ( !pcCredit || !pcCredit->iID || pcCredit->iMapID != psBotData->iMapID )
			{
				pcCredit = NULL;
				double dBest = 250000.0;
				for ( int j = 0; j < PLAYERS_MAX; j++ )
				{
					User * pcU = USERDATATOUSER( &USERSDATA[j] );
					if ( pcU && pcU->pcUserData && pcU->pcUserData->iID && pcU->IsValidAndInGame() && pcU->pcUserData->iMapID == psBotData->iMapID )
					{
						int iDX = pcU->pcUserData->sPosition.iX - psBotData->iX;
						int iDZ = pcU->pcUserData->sPosition.iZ - psBotData->iZ;
						double dD = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );
						if ( dD < dBest )
						{
							dBest = dD;
							pcCredit = pcU->pcUserData;
						}
					}
				}
			}

			// Monsters in PT-EU store real HP in Unit::sHPLong via TakeHealth() while keeping sCharacterData.sHP.sCur at MONSTER_HP_OVERRIDE (30000)
			pcTarget->TakeHealth( iDmg );
			MAPSERVER->SendUnitDamageInfoTextToNearbyPlayers( pcCredit, pcTarget, iDmg, FALSE, 0, EDamageTextType::Damage );

			if ( pcTarget->GetCurrentHealth() <= 0 )
			{
				pcTarget->CheckHealthStatusAfterDamageReceived( pcCredit );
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

void CBotServerHandler::UpdateLeavingAI( SBotServer * psBotData, DWORD dwNow )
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
	int iStep = 650;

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

void CBotServerHandler::UpdateCompanionAI( SBotServer * psBotData, DWORD dwNow )
{
	UserData * pcOwner = psBotData->dwOwnerID ? USERSERVER->GetUserdata( psBotData->dwOwnerID ) : NULL;
	if ( !pcOwner || !pcOwner->iID )
	{
		psBotData->eMode = BOTMODE_Hunter;
		psBotData->dwOwnerID = 0;
		return;
	}

	// Follow owner across maps or if too far away
	int iDX = pcOwner->sPosition.iX - psBotData->iX;
	int iDZ = pcOwner->sPosition.iZ - psBotData->iZ;
	double dOwnerDist = std::sqrt( (double)iDX * (double)iDX + (double)iDZ * (double)iDZ );

	if ( pcOwner->iMapID != psBotData->iMapID || dOwnerDist > 180000.0 )
	{
		psBotData->iMapID = pcOwner->iMapID;
		psBotData->iX = pcOwner->sPosition.iX + ((rand() % 18000) - 9000);
		psBotData->iY = pcOwner->sPosition.iY;
		psBotData->iZ = pcOwner->sPosition.iZ + ((rand() % 18000) - 9000);
		psBotData->iHomeX = psBotData->iX;
		psBotData->iHomeY = psBotData->iY;
		psBotData->iHomeZ = psBotData->iZ;
		psBotData->dwTargetMonsterID = 0;
		return;
	}

	// Priestess / Shaman companion auto-heals owner when hurt
	if ( (psBotData->sCharInfo.iClass == CHARACTERCLASS_Priestess || psBotData->sCharInfo.iClass == CHARACTERCLASS_Shaman) && dwNow >= psBotData->dwNextHealTime )
	{
		int iCurHP = (int)pcOwner->sCharacterData.sHP.sCur;
		int iMaxHP = (int)pcOwner->sCharacterData.sHP.sMax;
		if ( iMaxHP > 0 && iCurHP > 0 && iCurHP < (iMaxHP * 80) / 100 )
		{
			int iHeal = 25 + (psBotData->sCharInfo.iLevel * 6);
			int iNewHP = iCurHP + iHeal;
			if ( iNewHP > iMaxHP ) iNewHP = iMaxHP;
			pcOwner->sCharacterData.sHP.sCur = (short)iNewHP;
			psBotData->dwNextHealTime = dwNow + 6000;
			STRINGCOPY( psBotData->szTextSay, "Curando!" );
			psBotData->bSay = TRUE;
		}
	}

	// Keep reasonably close to owner before chasing monsters
	if ( dOwnerDist > 55000.0 )
	{
		psBotData->dwTargetMonsterID = 0;
		int iStep = 450;
		double dScale = (double)iStep / dOwnerDist;
		psBotData->iX += (int)(iDX * dScale);
		psBotData->iZ += (int)(iDZ * dScale);
		psBotData->iY = pcOwner->sPosition.iY;
		SnapBotToGround( psBotData );
		psBotData->sAngleY = ComputePTAngle( iDX, iDZ );
		psBotData->bMoving = TRUE;
		psBotData->bRunning = TRUE;
		psBotData->bAttacking = FALSE;
		return;
	}

	// Assist by fighting nearby monsters
	UnitData * pcMon = FindNearestMonster( psBotData, 100000 );
	if ( pcMon )
	{
		UpdateHunterAI( psBotData, dwNow );
		return;
	}

	// Stand near owner when idle
	if ( dOwnerDist > 16000.0 )
	{
		int iStep = 260;
		double dScale = (double)iStep / dOwnerDist;
		psBotData->iX += (int)(iDX * dScale);
		psBotData->iZ += (int)(iDZ * dScale);
		psBotData->iY = pcOwner->sPosition.iY;
		SnapBotToGround( psBotData );
		psBotData->sAngleY = ComputePTAngle( iDX, iDZ );
		psBotData->bMoving = TRUE;
		psBotData->bRunning = FALSE;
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

	psBot->eMode = BOTMODE_Companion;
	psBot->dwOwnerID = pcUser->pcUserData->iID;
	psBot->dwNextHealTime = TICKCOUNT + 1000;
	psBot->bAutoAI = TRUE;
	STRINGCOPY( psBot->szTextSay, "Voy contigo, lider!" );
	psBot->bSay = TRUE;
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s se unio a tu equipo!", psBot->sCharInfo.szName );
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

	psBot->eMode = BOTMODE_Hunter;
	psBot->dwOwnerID = 0;
	STRINGCOPY( psBot->szTextSay, "Nos vemos luego!" );
	psBot->bSay = TRUE;
	CHATSERVER->SendChatEx( pcUser, CHATCOLOR_Global, "> %s salio de tu equipo.", psBot->sCharInfo.szName );
	return TRUE;
}

void CBotServerHandler::SnapBotToGround( SBotServer * psBotData )
{
	if ( !psBotData || psBotData->iMapID < 0 || psBotData->iMapID >= NUM_MAPS || !MAPSDATA )
		return;

	Map * pcMap = MAPSDATA + psBotData->iMapID;
	if ( !pcMap || !pcMap->pcStage )
		return;

	int iGroundY = pcMap->pcStage->GetHighestPoint( psBotData->iX, psBotData->iY + (32 << 8), psBotData->iZ, 0x2000 );
	if ( iGroundY == (-32767) )
		iGroundY = pcMap->pcStage->GetHighestPoint( psBotData->iX, psBotData->iZ );

	if ( iGroundY != (-32767) )
		psBotData->iY = iGroundY;
}

void CBotServerHandler::SendBotStatusToNearby( SBotServer * psBotData )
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
	sPacketGroup.sPlayData.sUnk = (short)psBotData->iMapID;
	sPacketGroup.sPlayData.sHp[0] = psBotData->sCharInfo.sHP.sMax;
	sPacketGroup.sPlayData.sHp[1] = psBotData->sCharInfo.sHP.sMax;
	sPacketGroup.sPlayData.sHPLong.iMin = psBotData->sCharInfo.sHP.sMax;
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

	if ( psBotData->bAttacking )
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
	sPacketGroup.sPlayBuffData.sPlayBuff.sStickItems[3] = -1;
	sPacketGroup.sPlayBuffData.sPlayBuff.dwTargetSerial = psBotData->bAttacking ? psBotData->dwTargetMonsterID : 0;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( pcUser && pcUser->pcUserData && pcUser->pcUserData->iID && pcUser->IsValidAndInGame() )
		{
			if ( pcUser->pcUserData->iMapID == psBotData->iMapID || (psBotData->iMapID == MAPID_RicartenTown && Inside( pcUser->pcUserData->sPosition.iX, pcUser->pcUserData->sPosition.iZ )) )
			{
				if ( psBotData->bSay )
					CHATSERVER->SendUserBoxChat( pcUser->pcUserData, psBotData->dwObjectID, "%s: %s", psBotData->sCharInfo.szName, psBotData->szTextSay );

				SENDPACKET( pcUser, &sPacketGroup );
			}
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
	SnapBotToGround( psBotData );
	psBotData->iHomeY			= psBotData->iY;
	psBotData->iPrevY			= psBotData->iY;
	psBotData->iTargetY		= psBotData->iY;
	psBotData->iRoamRadius		= iRoamRadius;
	EquipStarterWeapon( psBotData, eClass );
	psBotData->bMoving			= FALSE;
	psBotData->bRunning			= FALSE;
	psBotData->bAttacking		= FALSE;
	psBotData->bAutoAI			= TRUE;
	psBotData->dwTime			= TICKCOUNT + 200;
	psBotData->dwNextMoveTime	= TICKCOUNT + 1000 + (rand() % 3000);
	psBotData->dwNextChatTime	= TICKCOUNT + 25000 + (rand() % 45000);
	psBotData->dwNextAttackTime = TICKCOUNT + 500;
	psBotData->dwNextShopSignTime = TICKCOUNT + 500;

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
			PacketBotLogin sPacket;
			sPacket.iLength = sizeof( PacketBotLogin );
			sPacket.iHeader = PKTHDR_NetBotAdd;
			sPacket.dwObjectID = psBotData->dwObjectID;
			sPacket.bAdd = FALSE;
			NETSERVER->SendBotAdd( &sPacket );
			ZeroMemory( psBotData, sizeof( SBotServer ) );
			iDeleted++;
		}
	}
	return iDeleted;
}

BOOL CBotServerHandler::DeleteBot(const char * pszCharName )
{
	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psBotData->bValid && STRINGCOMPAREI( psBotData->sCharInfo.szName, pszCharName ) )
		{
			PacketBotLogin sPacket;
			sPacket.iLength = sizeof( PacketBotLogin );
			sPacket.iHeader = PKTHDR_NetBotAdd;
			sPacket.dwObjectID = psBotData->dwObjectID;
			sPacket.bAdd = FALSE;
			NETSERVER->SendBotAdd( &sPacket );
			ZeroMemory( psBotData, sizeof( SBotServer ) );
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
		case MAPID_RicartenTown:
		case MAPID_PillaiTown:
			return 20 + (rand() % 55);
		default:
			return iPlayerLv > 10 ? iPlayerLv : 15;
	}
}

void CBotServerHandler::PopulateWorldForPlayers( DWORD dwNow )
{
	if ( !bAutoWorldEnabled || dwNow < dwNextAutoPopulateTime )
		return;

	dwNextAutoPopulateTime = dwNow + 4000;

	for ( int j = 0; j < PLAYERS_MAX; j++ )
	{
		User * pcUser = USERDATATOUSER( &USERSDATA[j] );
		if ( !pcUser || !pcUser->pcUserData || !pcUser->pcUserData->iID || !pcUser->IsValidAndInGame() )
			continue;

		int iMapID = pcUser->pcUserData->iMapID;
		if ( iMapID < 0 || iMapID >= 64 )
			continue;

		if ( baMapPopulated[iMapID] )
			continue;

		baMapPopulated[iMapID] = TRUE;

		int iX = pcUser->pcUserData->sPosition.iX;
		int iY = pcUser->pcUserData->sPosition.iY;
		int iZ = pcUser->pcUserData->sPosition.iZ;
		int iBaseLv = GetZoneRecommendedLevel( iMapID, pcUser->pcUserData->sCharacterData.iLevel );

		auto MarkAuto = [this]( const char * pszName )
		{
			SBotServer * p = FindBotByName( pszName );
			if ( p ) p->bAutoSpawned = TRUE;
		};

		BOOL bIsTown = (iMapID == MAPID_RicartenTown || iMapID == MAPID_PillaiTown || iMapID == MAPID_NaviskoTown);
		if ( bIsTown )
		{
			char szName[32];
			STRINGFORMAT( szName, "Neo_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Fighter, GetZoneRecommendedLevel( iMapID, iBaseLv ), iX + 18000, iY, iZ + 14000, iMapID, 50000, BOTMODE_IdleRoam ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "Lyra_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Archer, GetZoneRecommendedLevel( iMapID, iBaseLv ), iX - 20000, iY, iZ + 16000, iMapID, 48000, BOTMODE_IdleRoam ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "Zed_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Pikeman, GetZoneRecommendedLevel( iMapID, iBaseLv ), iX + 16000, iY, iZ - 20000, iMapID, 52000, BOTMODE_IdleRoam ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "ShopM_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Priestess, 45, iX + 26000, iY, iZ + 8000, iMapID, 0, BOTMODE_Shop, "Vendo Jera / Sheltoms!" ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "ShopA_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Assassin, 60, iX - 24000, iY, iZ - 10000, iMapID, 0, BOTMODE_Shop, "Forces y Core baratos!" ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "AFK_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Knight, 70, iX + 10000, iY, iZ - 26000, iMapID, 0, BOTMODE_AFK ) ) MarkAuto( szName );
		}
		else
		{
			char szName[32];
			STRINGFORMAT( szName, "H1_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Knight, iBaseLv + 1, iX + 20000, iY, iZ + 15000, iMapID, 50000, BOTMODE_Hunter ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "H2_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Archer, iBaseLv, iX - 20000, iY, iZ + 14000, iMapID, 50000, BOTMODE_Hunter ) ) MarkAuto( szName );

			STRINGFORMAT( szName, "H3_%d", iMapID );
			if ( CreateBotPreset( szName, CHARACTERCLASS_Priestess, iBaseLv, iX + 14000, iY, iZ - 22000, iMapID, 50000, BOTMODE_Hunter ) ) MarkAuto( szName );
		}
	}
}

void CBotServerHandler::SetAutoWorldEnabled( BOOL bEnabled )
{
	bAutoWorldEnabled = bEnabled;
	if ( bEnabled )
		dwNextAutoPopulateTime = 0;
}

void CBotServerHandler::Tick()
{
	if ( LOGIN_SERVER )
		return;

	DWORD dwNow = TICKCOUNT;

	PopulateWorldForPlayers( dwNow );

	for ( int i = 0; i < _MAX_BOTSERVER; i++ )
	{
		SBotServer * psBotData = sBotData + i;
		if ( psBotData->bValid && psBotData->dwTime < dwNow )
		{
			// Sleep auto-spawned bots when no player is currently in their map (saves CPU & network)
			if ( psBotData->bAutoSpawned && psBotData->eMode != BOTMODE_Companion && !HasPlayerInMap( psBotData->iMapID ) )
			{
				psBotData->dwTime = dwNow + 2000;
				continue;
			}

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
						break;
					case BOTMODE_Hunter:
						UpdateHunterAI( psBotData, dwNow );
						break;
					case BOTMODE_Leaving:
						UpdateLeavingAI( psBotData, dwNow );
						if ( !psBotData->bValid )
							continue;
						break;
					case BOTMODE_Companion:
						UpdateCompanionAI( psBotData, dwNow );
						break;
					default:
						UpdateRoamAI( psBotData, dwNow );
						break;
				}
			}

			psBotData->dwTime = dwNow + ((psBotData->eMode == BOTMODE_Shop || psBotData->eMode == BOTMODE_AFK) ? 1000 : 33);
			SendBotStatusToNearby( psBotData );
		}
	}
}
