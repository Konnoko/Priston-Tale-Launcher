#include "stdafx.h"
#include "CCharacterScreen.h"

namespace
{
	struct UnitRenderTrack
	{
		UnitData * pcUnit;
		DWORD dwLastRenderTick;
		char szOriginalBody[64];
		char szOriginalHead[64];
		int iLastFaceIndex;
	};

	static std::vector<UnitRenderTrack> s_vTrackedUnits;

	struct PatchedModelEntry
	{
		ModelData * psModel;
		DWORD dwClassBit;
		bool bIsM4f;
		int iPatchedCount;
		int iOrigCount;
		char szModelAnimFile[64];
	};

	static std::vector<PatchedModelEntry> s_vPatchedModels;
	static ModelData * s_psCachedPikemanSrc = NULL;
	static bool s_bTriedLoadPikemanSrc = false;
	static bool s_bAnimLogTruncated = false;
	static int s_iAnimStateLogCount = 0;
	static int s_iLastLoggedAction = -999;
	static int s_iLastLoggedAnimType = -999;
	static unsigned int s_uLastLoggedWeapon = 0xFFFFFFFFu;
	static int s_iLastLoggedSkill = -999;
	static const ModelData * s_psLastLoggedBody = NULL;

	static bool s_bSwappingModel = false;
	static bool s_bCanToggleFemale = false;
	static bool s_bCreateFemale = false;
	static bool s_bSwapBlocked = false;
	static DWORD s_dwLastSwapTick = 0;
	static DWORD s_dwLastUnnamedRenderTick = 0;
	static ECharacterClass s_eActiveMaleClass = CHARACTERCLASS_None;
	static UnitData * s_pcActiveCreationUnit = NULL;
	static int s_iDesiredFaceIndex = 1;
	static char s_szActiveFemaleBody[64] = { 0 };
	static char s_szActiveFemaleHead[64] = { 0 };
	static char s_szActiveFemaleLabel[32] = { 0 };
	static char s_szGenderStatus[128] = { 0 };
	static DWORD s_dwGenderStatusTick = 0;
	static bool s_bPrevF8Down = false;

	static char s_szPendingFemaleChar[32] = { 0 };
	static ECharacterClass s_ePendingFemaleClass = CHARACTERCLASS_None;
	static char s_szPendingFemaleBody[64] = { 0 };
	static char s_szPendingFemaleHead[64] = { 0 };
	static int s_iPendingStableChecks = 0;
	static DWORD s_dwWorldEnteredTick = 0;
	static DWORD s_dwLastWorldCheckTick = 0;
	static DWORD s_dwHeadlessSinceTick = 0;
	static char s_szLastCheckedWorldChar[32] = { 0 };
	static int s_iWorldRepairAttempts = 0;

	Rectangle2D GetGenderButtonRect()
	{
		int iW = 360;
		int iH = 48;
		int iX = (RESOLUTION_WIDTH >> 1) - (iW >> 1);
		int iY = 76;
		return Rectangle2D( iX, iY, iW, iH );
	}

	int GetUnitRectHeight( const UnitData * pcUnit )
	{
		if ( !pcUnit )
			return 0;

		int iH = pcUnit->rRenderRectangle.bottom - pcUnit->rRenderRectangle.top;
		return (iH > 0) ? iH : 0;
	}

	bool IsUnitBetterCandidate( const UnitData * pcCandidate, const UnitData * pcCurrent )
	{
		if ( !pcCandidate )
			return false;
		if ( !pcCurrent )
			return true;

		int iCandZ = pcCandidate->sRenderPoint.iZ;
		int iCurZ = pcCurrent->sRenderPoint.iZ;
		if ( iCandZ > 0 && iCurZ > 0 && iCandZ != iCurZ )
		{
			// Significantly closer to camera wins (character creation carousel puts selected class in front)
			if ( iCandZ < (iCurZ * 95) / 100 )
				return true;
			if ( iCurZ < (iCandZ * 95) / 100 )
				return false;
		}

		int iCandH = GetUnitRectHeight( pcCandidate );
		int iCurH = GetUnitRectHeight( pcCurrent );
		if ( iCandH != iCurH )
			return iCandH > iCurH;

		return (iCandZ > 0 && iCurZ > 0) ? (iCandZ < iCurZ) : false;
	}

	void ClearActiveToggleState()
	{
		s_bCanToggleFemale = false;
		s_bCreateFemale = false;
		s_bSwapBlocked = false;
		s_dwLastSwapTick = 0;
		s_dwLastUnnamedRenderTick = 0;
		s_eActiveMaleClass = CHARACTERCLASS_None;
		s_pcActiveCreationUnit = NULL;
		s_iDesiredFaceIndex = 1;
		s_szActiveFemaleBody[0] = '\0';
		s_szActiveFemaleHead[0] = '\0';
		s_szActiveFemaleLabel[0] = '\0';
	}

	void ResetPreviewTracking()
	{
		s_vTrackedUnits.clear();
		s_bSwappingModel = false;
		s_dwWorldEnteredTick = 0;
		s_dwLastWorldCheckTick = 0;
		s_dwHeadlessSinceTick = 0;
		s_szLastCheckedWorldChar[0] = '\0';
		s_iWorldRepairAttempts = 0;
		s_iPendingStableChecks = 0;
		ClearActiveToggleState();
	}

	bool ModelFileExists( const char * pszPath )
	{
		if ( !pszPath || pszPath[0] == '\0' )
			return false;

		if ( FILEEXIST( pszPath ) )
			return true;

		char szInx[64] = { 0 };
		STRINGCOPYLEN( szInx, sizeof( szInx ), pszPath );
		int iLen = lstrlenA( szInx );
		if ( iLen > 3 )
		{
			szInx[iLen - 3] = 'i';
			szInx[iLen - 2] = 'n';
			szInx[iLen - 1] = 'x';
			if ( FILEEXIST( szInx ) )
				return true;
		}

		return false;
	}

	int ExtractHeadFaceIndex( const char * pszHeadModel )
	{
		if ( !pszHeadModel || pszHeadModel[0] == '\0' )
			return 1;

		int iLen = lstrlenA( pszHeadModel );
		for ( int i = iLen - 1; i >= 2; --i )
		{
			if ( pszHeadModel[i] == '.' )
			{
				char c1 = pszHeadModel[i - 2];
				char c2 = pszHeadModel[i - 1];
				if ( c1 >= '0' && c1 <= '9' && c2 >= '0' && c2 <= '9' )
				{
					int iVal = ((c1 - '0') * 10) + (c2 - '0');
					if ( iVal >= 1 && iVal <= 13 )
						return iVal;
				}
				break;
			}
		}
		return 1;
	}

	void BuildStarterBodyPath( const char * pszStarterBody, const char * pszDefaultBody, char * pszOut, size_t uOutSize )
	{
		if ( !pszOut || uOutSize == 0 )
			return;
		pszOut[0] = '\0';

		if ( pszStarterBody && ModelFileExists( pszStarterBody ) )
		{
			STRINGCOPYLEN( pszOut, (int)uOutSize, pszStarterBody );
			return;
		}
		if ( pszDefaultBody && ModelFileExists( pszDefaultBody ) )
		{
			STRINGCOPYLEN( pszOut, (int)uOutSize, pszDefaultBody );
		}
	}

	void BuildHeadPathWithFace( const char * pszHeadFmt, int iFaceIndex, char * pszOut, size_t uOutSize )
	{
		if ( !pszOut || uOutSize == 0 || !pszHeadFmt )
			return;

		pszOut[0] = '\0';
		char szCandidate[64] = { 0 };
		STRINGFORMAT( szCandidate, pszHeadFmt, iFaceIndex );
		if ( iFaceIndex != 1 && !ModelFileExists( szCandidate ) )
		{
			STRINGFORMAT( szCandidate, pszHeadFmt, 1 );
		}
		if ( ModelFileExists( szCandidate ) )
		{
			STRINGCOPYLEN( pszOut, (int)uOutSize, szCandidate );
		}
	}

	UnitRenderTrack * FindTrack( UnitData * pcUnit )
	{
		for ( size_t i = 0; i < s_vTrackedUnits.size(); ++i )
		{
			if ( s_vTrackedUnits[i].pcUnit == pcUnit )
				return &s_vTrackedUnits[i];
		}
		return NULL;
	}

	void CaptureOriginalMalePaths( UnitRenderTrack & sTrack )
	{
		UnitData * pcUnit = sTrack.pcUnit;
		if ( !pcUnit || pcUnit->sCharacterData.szName[0] != '\0' )
			return;

		if ( !UnitData::IsMaleCharacterClass( (int)pcUnit->sCharacterData.iClass ) )
			return;

		if ( pcUnit->sCharacterData.Player.szBodyModel[0] != '\0' &&
			!UnitData::IsFemaleBodyModelPath( pcUnit->sCharacterData.Player.szBodyModel ) )
		{
			STRINGCOPY( sTrack.szOriginalBody, pcUnit->sCharacterData.Player.szBodyModel );
		}

		if ( pcUnit->sCharacterData.Player.szHeadModel[0] != '\0' &&
			!UnitData::IsFemaleHeadModelPath( pcUnit->sCharacterData.Player.szHeadModel ) )
		{
			STRINGCOPY( sTrack.szOriginalHead, pcUnit->sCharacterData.Player.szHeadModel );
			int iFace = ExtractHeadFaceIndex( pcUnit->sCharacterData.Player.szHeadModel );
			sTrack.iLastFaceIndex = iFace;
		}
	}

	void UploadTexturesNow()
	{
		CALL( 0x0048A260 );
		EXETexture::GetInstance()->ReadTextures();
	}

	bool SafeContainsI( const char * pszHaystack, size_t uMaxLen, const char * pszNeedle )
	{
		if ( !pszHaystack || !pszNeedle || pszNeedle[0] == '\0' )
			return false;
		size_t uNeedleLen = strlen( pszNeedle );
		if ( uNeedleLen == 0 || uNeedleLen > uMaxLen )
			return false;

		size_t uHayLen = 0;
		while ( uHayLen < uMaxLen && pszHaystack[uHayLen] != '\0' )
			++uHayLen;
		if ( uHayLen < uNeedleLen )
			return false;

		for ( size_t i = 0; i <= uHayLen - uNeedleLen; ++i )
		{
			bool bMatch = true;
			for ( size_t j = 0; j < uNeedleLen; ++j )
			{
				char a = pszHaystack[i + j];
				char b = pszNeedle[j];
				if ( a >= 'A' && a <= 'Z' ) a = (char)(a + ('a' - 'A'));
				if ( b >= 'A' && b <= 'Z' ) b = (char)(b + ('a' - 'A'));
				if ( a != b )
				{
					bMatch = false;
					break;
				}
			}
			if ( bMatch )
				return true;
		}
		return false;
	}

	void WriteAnimDebugLine( const char * pszLine )
	{
		if ( !pszLine )
			return;
		FILE * pLog = NULL;
		const char * pszMode = s_bAnimLogTruncated ? "a" : "w";
		if ( fopen_s( &pLog, "anim_debug.log", pszMode ) == 0 && pLog )
		{
			s_bAnimLogTruncated = true;
			fprintf( pLog, "[%lu] %s\n", (unsigned long)TICKCOUNT, pszLine );
			fclose( pLog );
		}
	}

	void DumpModelAnimationTable( const char * pszTag, const ModelData * psModel, int iMaxEntries )
	{
		if ( !psModel )
			return;
		const int iCount = (psModel->iNumModelAnimation > 512) ? 512 : psModel->iNumModelAnimation;
		char szLine[320] = { 0 };
		STRINGFORMAT( szLine, "%s ptr=0x%p count=%d model='%.50s' anim='%.50s'",
			pszTag, psModel, iCount, psModel->szModelPath, psModel->szModelDataAnimationFile );
		WriteAnimDebugLine( szLine );

		int iLogged = 0;
		for ( int i = 0; i < iCount && iLogged < iMaxEntries; ++i )
		{
			const ModelAnimation & s = psModel->saModelAnimation[i];
			if ( s.iType == ANIMATIONTYPE_None && s.iBeginFrame == 0 && s.iEndFrame == 0 )
				continue;
			const int iSafeItems = (s.iItemIndexCount > 52) ? 52 : ((s.iItemIndexCount < 0) ? 0 : s.iItemIndexCount);
			WORD w0 = (iSafeItems > 0) ? s.eaItemIndex[0] : 0;
			WORD w1 = (iSafeItems > 1) ? s.eaItemIndex[1] : 0;
			WORD w2 = (iSafeItems > 2) ? s.eaItemIndex[2] : 0;
			WORD w3 = (iSafeItems > 3) ? s.eaItemIndex[3] : 0;
			STRINGFORMAT( szLine, "  [%02d] type=0x%04X f=%d..%d flag=0x%04X items=%d(%X,%X,%X,%X) sk=(%u,%u,%u,%u) map=%u loop=%d",
				i, (unsigned int)s.iType, s.iBeginFrame, s.iEndFrame, (unsigned int)s.eClassFlag,
				s.iItemIndexCount, (unsigned int)w0, (unsigned int)w1, (unsigned int)w2, (unsigned int)w3,
				(unsigned int)s.uaSkill[0], (unsigned int)s.uaSkill[1], (unsigned int)s.uaSkill[2], (unsigned int)s.uaSkill[3],
				(unsigned int)s.eMapTypeFlag, (int)s.bLoop );
			WriteAnimDebugLine( szLine );
			iLogged++;
		}
	}

	bool IsAssassinM6Skeleton( const ModelData * psModel )
	{
		if ( !psModel )
			return false;
		return SafeContainsI( psModel->szModelDataAnimationFile, sizeof( psModel->szModelDataAnimationFile ), "m6bip" ) ||
			SafeContainsI( psModel->szModelDataAnimationFile, sizeof( psModel->szModelDataAnimationFile ), "m6.in" );
	}

	bool IsRetargetedPikemanModel( const UnitData * pcUnit, const ModelData * psModel )
	{
		UNREFERENCED_PARAMETER( pcUnit );
		if ( !psModel )
			return false;

		// Ground truth is szModelDataAnimationFile (NEVER read szBoneModelFilePath union).
		// If E001_m4f.inx still points to M6Bip.in on disk, it is NOT M4fBip.inx!
		// Never mutate M6Bip.in in-place or strip 0x0100 (breaks Assassin & crashes on char switch).
		if ( IsAssassinM6Skeleton( psModel ) )
			return false;

		if ( SafeContainsI( psModel->szModelDataAnimationFile, sizeof( psModel->szModelDataAnimationFile ), "m4f" ) )
			return true;
		if ( SafeContainsI( psModel->szModelDataAnimationFile, sizeof( psModel->szModelDataAnimationFile ), "m4bip" ) )
			return true;
		if ( SafeContainsI( psModel->szModelPath, sizeof( psModel->szModelPath ), "m4f" ) )
			return true;

		return false;
	}

	bool IsAssassinDaggerEntry( const ModelAnimation & s )
	{
		const int iCnt = (s.iItemIndexCount > 52) ? 52 : ((s.iItemIndexCount < 0) ? 0 : s.iItemIndexCount);
		for ( int k = 0; k < iCnt; ++k )
		{
			WORD w = s.eaItemIndex[k];
			if ( w >= 0x0125 && w <= 0x0128 )
				return true;
		}
		for ( int k = 0; k < 8; ++k )
		{
			if ( s.uaSkill[k] >= 163 && s.uaSkill[k] <= 182 )
				return true;
		}
		return false;
	}

	bool IsPikemanTwoHandWeaponEntry( const ModelAnimation & s )
	{
		const int iCnt = (s.iItemIndexCount > 52) ? 52 : ((s.iItemIndexCount < 0) ? 0 : s.iItemIndexCount);
		for ( int k = 0; k < iCnt; ++k )
		{
			WORD w = s.eaItemIndex[k];
			// Scythes/Spears (0x31..0x36), Two-handed Polearms (0x4E..0x55), Javelins (0x71..0x74)
			if ( w == 0x0031 || w == 0x0032 || w == 0x0035 || w == 0x0036 ||
				w == 0x004E || w == 0x0052 || w == 0x0053 || w == 0x0054 ||
				(w >= 0x0071 && w <= 0x0074) )
			{
				return true;
			}
		}
		return false;
	}

	void LogUnitAnimStateIfChanged( const UnitData * pcUnit )
	{
		if ( !pcUnit || pcUnit != UNITDATA || s_iAnimStateLogCount >= 60 )
			return;
		if ( !UnitData::IsMaleCharacterClass( (int)pcUnit->sCharacterData.iClass ) )
			return;
		if ( !UnitData::IsFemaleBodyModelPath( pcUnit->sCharacterData.Player.szBodyModel ) )
			return;

		int iAction = pcUnit->iAction;
		int iAnimType = (pcUnit->psModelAnimation != NULL) ? (int)pcUnit->psModelAnimation->iType : -1;
		unsigned int uWeapon = (unsigned int)pcUnit->eWeaponItemID;
		int iSkill = (int)pcUnit->sActiveSkill.cSkillTinyID;
		const ModelData * psBody = pcUnit->psBody;

		if ( iAction == s_iLastLoggedAction &&
			iAnimType == s_iLastLoggedAnimType &&
			uWeapon == s_uLastLoggedWeapon &&
			iSkill == s_iLastLoggedSkill &&
			psBody == s_psLastLoggedBody )
		{
			return;
		}

		s_iLastLoggedAction = iAction;
		s_iLastLoggedAnimType = iAnimType;
		s_uLastLoggedWeapon = uWeapon;
		s_iLastLoggedSkill = iSkill;
		s_psLastLoggedBody = psBody;
		s_iAnimStateLogCount++;

		const bool bIsM4f = IsRetargetedPikemanModel( pcUnit, psBody );
		unsigned int uFlag = (pcUnit->psModelAnimation != NULL) ? (unsigned int)pcUnit->psModelAnimation->eClassFlag : 0;
		int iItems = (pcUnit->psModelAnimation != NULL) ? pcUnit->psModelAnimation->iItemIndexCount : -1;
		int iStart = pcUnit->iStartFrame / 160;
		int iEnd = pcUnit->iEndFrame / 160;

		char szLine[320] = { 0 };
		STRINGFORMAT( szLine, "STATE #%02d body='%.40s' psBody=0x%p m4f=%d wep=0x%08X anim=0x%04X act=%d f=%d..%d sk=%d flag=0x%04X items=%d",
			s_iAnimStateLogCount, pcUnit->sCharacterData.Player.szBodyModel, psBody, (int)bIsM4f,
			uWeapon, (unsigned int)(iAnimType >= 0 ? iAnimType : 0), iAction, iStart, iEnd, iSkill, uFlag, iItems );
		WriteAnimDebugLine( szLine );
	}

	ModelData * GetOriginalPikemanModelData()
	{
		if ( s_psCachedPikemanSrc &&
			s_psCachedPikemanSrc->iNumModelAnimation > 0 &&
			s_psCachedPikemanSrc->iNumModelAnimation <= 512 &&
			s_psCachedPikemanSrc->szModelPath[0] != '\0' )
		{
			return s_psCachedPikemanSrc;
		}

		EXEModelData * psExe = Game::ReadInx( (char *)"char\\tmABCD\\C001.ini" );
		if ( psExe && psExe->psModelData && psExe->psModelData->iNumModelAnimation > 0 && psExe->psModelData->iNumModelAnimation <= 512 )
		{
			s_psCachedPikemanSrc = psExe->psModelData;
		}
		else
		{
			s_bTriedLoadPikemanSrc = true;
		}
		return s_psCachedPikemanSrc;
	}

	bool SkillBytesEqual( const unsigned char a[8], const unsigned char b[8] )
	{
		for ( int i = 0; i < 8; ++i )
		{
			if ( a[i] != b[i] )
				return false;
		}
		return true;
	}

	bool HasAnySkillByte( const unsigned char a[8] )
	{
		for ( int i = 0; i < 8; ++i )
		{
			if ( a[i] != 0 )
				return true;
		}
		return false;
	}

	void CopyPikemanAnimMeta( ModelAnimation & sDst, const ModelAnimation & sSrc, DWORD dwClassBit )
	{
		// Preserve sDst's own SMB frame range & keys (iKey1, iBeginFrame, iKey2, iEndFrame).
		const int iDstStart = sDst.iBeginFrame;
		const int iDstEnd = sDst.iEndFrame;
		const int iSrcStart = sSrc.iBeginFrame;
		const int iSrcEnd = sSrc.iEndFrame;
		const int iDstSpan = iDstEnd - iDstStart;
		const int iSrcSpan = iSrcEnd - iSrcStart;

		for ( int k = 0; k < 4; ++k )
		{
			int iEv = sSrc.iaEventFrame[k];
			if ( iEv > 0 && iSrcSpan > 0 && iDstSpan > 0 && iSrcSpan != iDstSpan )
			{
				int iRel = iEv - iSrcStart;
				if ( iRel >= 0 && iRel <= iSrcSpan )
					iEv = iDstStart + (int)(((__int64)iRel * iDstSpan) / iSrcSpan);
				else
					iEv = iDstStart + (iDstSpan / 2);
			}
			else if ( iEv > 0 && iDstSpan > 0 )
			{
				if ( iEv < iDstStart ) iEv = iDstStart;
				if ( iEv > iDstEnd ) iEv = iDstEnd;
			}
			sDst.iaEventFrame[k] = iEv;
		}

		sDst.iType = sSrc.iType;
		sDst.iItemIndexCount = (sSrc.iItemIndexCount >= 0 && sSrc.iItemIndexCount <= 52) ? sSrc.iItemIndexCount : 0;
		ZeroMemory( sDst.eaItemIndex, sizeof( sDst.eaItemIndex ) );
		if ( sDst.iItemIndexCount > 0 )
			CopyMemory( sDst.eaItemIndex, sSrc.eaItemIndex, (size_t)sDst.iItemIndexCount * sizeof( WORD ) );
		sDst.eClassFlag = (EAnimationClassFlag)dwClassBit;
		CopyMemory( sDst.uaSkill, sSrc.uaSkill, sizeof( sDst.uaSkill ) );
		sDst.eMapTypeFlag = sSrc.eMapTypeFlag;
		sDst.bLoop = sSrc.bLoop;
		CopyMemory( sDst.uaValue, sSrc.uaValue, sizeof( sDst.uaValue ) );
		sDst.iSubFileFrameNumber = sSrc.iSubFileFrameNumber;
	}

	bool IsModelAlreadyPatched( ModelData * psModel, DWORD dwClassBit, bool bIsM4f )
	{
		for ( size_t i = 0; i < s_vPatchedModels.size(); ++i )
		{
			if ( s_vPatchedModels[i].psModel == psModel &&
				s_vPatchedModels[i].dwClassBit == dwClassBit &&
				s_vPatchedModels[i].bIsM4f == bIsM4f &&
				s_vPatchedModels[i].iPatchedCount == psModel->iNumModelAnimation &&
				STRINGCOMPAREI( s_vPatchedModels[i].szModelAnimFile, psModel->szModelDataAnimationFile ) )
			{
				return true;
			}
		}
		return false;
	}

	void MarkModelPatched( ModelData * psModel, DWORD dwClassBit, bool bIsM4f, int iOrigCount )
	{
		for ( size_t i = 0; i < s_vPatchedModels.size(); ++i )
		{
			if ( s_vPatchedModels[i].psModel == psModel && s_vPatchedModels[i].dwClassBit == dwClassBit )
			{
				s_vPatchedModels[i].bIsM4f = bIsM4f;
				s_vPatchedModels[i].iPatchedCount = psModel->iNumModelAnimation;
				s_vPatchedModels[i].iOrigCount = iOrigCount;
				STRINGCOPY( s_vPatchedModels[i].szModelAnimFile, psModel->szModelDataAnimationFile );
				return;
			}
		}
		PatchedModelEntry sEntry{};
		sEntry.psModel = psModel;
		sEntry.dwClassBit = dwClassBit;
		sEntry.bIsM4f = bIsM4f;
		sEntry.iPatchedCount = psModel->iNumModelAnimation;
		sEntry.iOrigCount = iOrigCount;
		STRINGCOPY( sEntry.szModelAnimFile, psModel->szModelDataAnimationFile );
		s_vPatchedModels.push_back( sEntry );
	}

	bool EntryHasAnyTypeAndMap( const ModelData * psModel, int iCount, DWORD dwClassBit, EAnimationType eType, unsigned int uMapFlag )
	{
		for ( int i = 0; i < iCount && i < 512; ++i )
		{
			const ModelAnimation & s = psModel->saModelAnimation[i];
			if ( s.iType != eType || s.iEndFrame <= s.iBeginFrame )
				continue;
			if ( ((DWORD)s.eClassFlag & dwClassBit) == 0 && s.eClassFlag != 0 )
				continue;
			unsigned int uM = (unsigned int)s.eMapTypeFlag;
			if ( uM > 2 ) uM = 0;
			if ( uM == uMapFlag || uM == 0 || uMapFlag == 0 )
				return true;
		}
		return false;
	}

	// Weapon-aware donor selection: prefer ARMED (2H scythe/spear) Pikeman entries
	// over unarmed town stances so fallbacks never drop the weapon grip.
	int FindBestFrameDonor( const ModelData * psModel, int iOrigCount, const bool * pbMatchedDst, DWORD dwClassBit, EAnimationType eTargetType )
	{
		int iBest = -1;
		int iBestScore = -100000;
		const bool bIsPikeman = (dwClassBit == (DWORD)ANIMATIONCLASSFLAG_Pikeman);

		for ( int i = 0; i < iOrigCount; ++i )
		{
			const ModelAnimation & s = psModel->saModelAnimation[i];
			if ( s.iEndFrame <= s.iBeginFrame || s.iType == ANIMATIONTYPE_None )
				continue;

			int iScore = -1;
			const bool bExactType = (s.iType == eTargetType);
			const bool bCombatAlt = (
				(eTargetType == ANIMATIONTYPE_Skill && s.iType == ANIMATIONTYPE_Attack) ||
				(eTargetType == ANIMATIONTYPE_Attack && s.iType == ANIMATIONTYPE_Skill) );

			if ( bExactType )
				iScore = 1000;
			else if ( bCombatAlt )
				iScore = 500;
			else if ( s.iType == ANIMATIONTYPE_Idle )
				iScore = 100;
			else
				continue;

			// Never pick Assassin dagger stance/run/attack/skill entries for a Pikeman!
			if ( bIsPikeman && IsAssassinDaggerEntry( s ) )
				iScore -= 5000;

			// Strongly prefer 2H scythe/spear/polearm weapon entries over generic 1H or unarmed
			if ( bIsPikeman && IsPikemanTwoHandWeaponEntry( s ) )
				iScore += 350;

			if ( pbMatchedDst && pbMatchedDst[i] )
				iScore += 200;
			if ( ((DWORD)s.eClassFlag & dwClassBit) != 0 )
				iScore += 150;
			if ( s.iItemIndexCount > 0 )
				iScore += 80 + (s.iItemIndexCount > 40 ? 40 : s.iItemIndexCount);
			if ( s.eMapTypeFlag == ModelAnimation::MAPTYPEFLAG_BattleField )
				iScore += 25;
			if ( eTargetType != ANIMATIONTYPE_Skill && !HasAnySkillByte( s.uaSkill ) )
				iScore += 15;

			if ( iScore > iBestScore )
			{
				iBestScore = iScore;
				iBest = i;
			}
		}

		return iBest;
	}

	bool HasMatchingPikemanEntry( const ModelData * psModel, int iCount, DWORD dwClassBit, const ModelAnimation & sSrc )
	{
		for ( int i = 0; i < iCount && i < 512; ++i )
		{
			const ModelAnimation & s = psModel->saModelAnimation[i];
			if ( s.iType != sSrc.iType || s.iEndFrame <= s.iBeginFrame )
				continue;
			if ( ((DWORD)s.eClassFlag & dwClassBit) == 0 )
				continue;
			if ( s.eMapTypeFlag != sSrc.eMapTypeFlag )
				continue;
			if ( !SkillBytesEqual( s.uaSkill, sSrc.uaSkill ) )
				continue;
			const int iCntA = (s.iItemIndexCount >= 0 && s.iItemIndexCount <= 52) ? s.iItemIndexCount : 0;
			const int iCntB = (sSrc.iItemIndexCount >= 0 && sSrc.iItemIndexCount <= 52) ? sSrc.iItemIndexCount : 0;
			if ( iCntA != iCntB )
				continue;
			if ( iCntA > 0 && memcmp( s.eaItemIndex, sSrc.eaItemIndex, (size_t)iCntA * sizeof( WORD ) ) != 0 )
				continue;
			return true;
		}
		return false;
	}

	void PatchModelAnimationsForMaleClass( const UnitData * pcUnit, ModelData * psModel, DWORD dwClassBit )
	{
		if ( !psModel || dwClassBit == 0 )
			return;

		const int iOrigCount = psModel->iNumModelAnimation;
		if ( iOrigCount <= 0 || iOrigCount > 512 )
			return;

		const bool bIsM4f = IsRetargetedPikemanModel( pcUnit, psModel );
		if ( IsModelAlreadyPatched( psModel, dwClassBit, bIsM4f ) )
			return;

		static const EAnimationType saEssentialTypes[] = {
			ANIMATIONTYPE_Idle,
			ANIMATIONTYPE_Walking,
			ANIMATIONTYPE_Running,
			ANIMATIONTYPE_Attack,
			ANIMATIONTYPE_Skill,
			ANIMATIONTYPE_Flinch,
			ANIMATIONTYPE_Die,
			ANIMATIONTYPE_Potion,
			ANIMATIONTYPE_Special,
			ANIMATIONTYPE_FallLow,
			ANIMATIONTYPE_FallHigh,
			ANIMATIONTYPE_Falling,
		};

		const bool bIsPikeman = (dwClassBit == (DWORD)ANIMATIONCLASSFLAG_Pikeman);
		ModelData * psPikemanSrc = bIsPikeman ? GetOriginalPikemanModelData() : NULL;
		if ( psPikemanSrc == psModel )
			psPikemanSrc = NULL;

		int iPikemanFlagged = 0;
		int iAssassinFlagged = 0;
		int iWeaponFiltered = 0;
		int iSkillWithId = 0;
		for ( int i = 0; i < iOrigCount; ++i )
		{
			const ModelAnimation & s = psModel->saModelAnimation[i];
			if ( s.iType == ANIMATIONTYPE_None || s.iEndFrame <= s.iBeginFrame )
				continue;
			if ( ((DWORD)s.eClassFlag & dwClassBit) != 0 )
				iPikemanFlagged++;
			if ( ((DWORD)s.eClassFlag & (DWORD)ANIMATIONCLASSFLAG_Assassin) != 0 )
				iAssassinFlagged++;
			if ( s.iItemIndexCount > 0 )
				iWeaponFiltered++;
			if ( s.iType == ANIMATIONTYPE_Skill && HasAnySkillByte( s.uaSkill ) )
				iSkillWithId++;
		}

		char szHdr[320] = { 0 };
		STRINGFORMAT( szHdr, "PATCH class=%d body='%.40s' m4f=%d orig=%d src=%d psFlag=%d assFlag=%d wepFilt=%d skId=%d",
			pcUnit ? (int)pcUnit->sCharacterData.iClass : 0,
			pcUnit ? pcUnit->sCharacterData.Player.szBodyModel : "",
			(int)bIsM4f, iOrigCount, psPikemanSrc ? psPikemanSrc->iNumModelAnimation : -1,
			iPikemanFlagged, iAssassinFlagged, iWeaponFiltered, iSkillWithId );
		WriteAnimDebugLine( szHdr );
		if ( bIsPikeman && !bIsM4f && pcUnit &&
			SafeContainsI( pcUnit->sCharacterData.Player.szBodyModel, sizeof( pcUnit->sCharacterData.Player.szBodyModel ), "m4f" ) &&
			IsAssassinM6Skeleton( psModel ) )
		{
			char szWarn[320] = { 0 };
			STRINGFORMAT( szWarn, "ERROR_MISMATCH: body='%.40s' loaded '%.40s' instead of 'char\\tmABCD\\M4fBip.in'! Run fix_m4fbip_inx.py or Parcheador .inx on E001_m4f.inx and Ce001_m4f.inx.",
				pcUnit->sCharacterData.Player.szBodyModel, psModel->szModelDataAnimationFile );
			WriteAnimDebugLine( szWarn );
		}
		DumpModelAnimationTable( "DST_BEFORE", psModel, 90 );
		if ( psPikemanSrc )
			DumpModelAnimationTable( "SRC_M4BIP", psPikemanSrc, 90 );

		// =========================================================================
		// CASE A: Retargeted Pikeman female model (M4fBip.inx)
		// =========================================================================
		if ( bIsM4f && psPikemanSrc != NULL )
		{
			const int iSrcCount = psPikemanSrc->iNumModelAnimation;
			bool abDstMatched[512] = { false };
			bool abSrcMatched[512] = { false };
			int iMatchedCount = 0;
			int iClonedCount = 0;
			const char * pszMode = "SMART_SYNC_M4F";

			// Case A1: M4fBip.inx already has clean Pikeman-only metadata (do NOT scramble it by index!)
			const bool bAlreadyCleanPikeman = (iPikemanFlagged >= 10 && iWeaponFiltered >= 4 && iAssassinFlagged == 0);
			if ( bAlreadyCleanPikeman )
			{
				pszMode = "KEEP_EXISTING_M4F";
				for ( int d = 0; d < iOrigCount; ++d )
				{
					const ModelAnimation & sDst = psModel->saModelAnimation[d];
					if ( sDst.iType != ANIMATIONTYPE_None && sDst.iEndFrame > sDst.iBeginFrame &&
						((DWORD)sDst.eClassFlag & dwClassBit) != 0 )
					{
						abDstMatched[d] = true;
						iMatchedCount++;
					}
				}
			}
			else
			{
				// Case A2: Smart matching that preserves frame identity and NEVER uses Assassin dagger frames!
				// Pass 1: exact (iType, iBeginFrame, iEndFrame) match
				for ( int s = 0; s < iSrcCount; ++s )
				{
					const ModelAnimation & sSrc = psPikemanSrc->saModelAnimation[s];
					if ( sSrc.iType == ANIMATIONTYPE_None || sSrc.iEndFrame <= sSrc.iBeginFrame )
						continue;
					for ( int d = 0; d < iOrigCount; ++d )
					{
						if ( abDstMatched[d] )
							continue;
						ModelAnimation & sDst = psModel->saModelAnimation[d];
						if ( bIsPikeman && IsAssassinDaggerEntry( sDst ) )
							continue;
						if ( sDst.iType == sSrc.iType && sDst.iBeginFrame == sSrc.iBeginFrame && sDst.iEndFrame == sSrc.iEndFrame )
						{
							CopyPikemanAnimMeta( sDst, sSrc, dwClassBit );
							abDstMatched[d] = true;
							abSrcMatched[s] = true;
							iMatchedCount++;
							break;
						}
					}
				}

				// Pass 2: exact index match ONLY when table counts match identically
				if ( iOrigCount == iSrcCount )
				{
					for ( int i = 0; i < iOrigCount; ++i )
					{
						if ( abDstMatched[i] || abSrcMatched[i] )
							continue;
						ModelAnimation & sDst = psModel->saModelAnimation[i];
						const ModelAnimation & sSrc = psPikemanSrc->saModelAnimation[i];
						if ( sSrc.iType == ANIMATIONTYPE_None || sSrc.iEndFrame <= sSrc.iBeginFrame )
							continue;
						if ( sDst.iType != sSrc.iType || sDst.iEndFrame <= sDst.iBeginFrame )
							continue;
						if ( bIsPikeman && IsAssassinDaggerEntry( sDst ) )
							continue;
						CopyPikemanAnimMeta( sDst, sSrc, dwClassBit );
						abDstMatched[i] = true;
						abSrcMatched[i] = true;
						iMatchedCount++;
					}
				}

				// Pass 3: match remaining by (iType, eMapTypeFlag, armed/unarmed parity) + closest duration span
				for ( int s = 0; s < iSrcCount; ++s )
				{
					if ( abSrcMatched[s] )
						continue;
					const ModelAnimation & sSrc = psPikemanSrc->saModelAnimation[s];
					if ( sSrc.iType == ANIMATIONTYPE_None || sSrc.iEndFrame <= sSrc.iBeginFrame )
						continue;
					const int iSrcSpan = sSrc.iEndFrame - sSrc.iBeginFrame;
					const bool bSrcArmed = (sSrc.iItemIndexCount > 0);
					int iBestD = -1;
					int iBestScore = -1000000;
					for ( int d = 0; d < iOrigCount; ++d )
					{
						if ( abDstMatched[d] )
							continue;
						const ModelAnimation & sDst = psModel->saModelAnimation[d];
						if ( sDst.iType != sSrc.iType || sDst.iEndFrame <= sDst.iBeginFrame )
							continue;
						if ( bIsPikeman && IsAssassinDaggerEntry( sDst ) )
							continue;
						if ( sDst.eMapTypeFlag != sSrc.eMapTypeFlag )
							continue;
						if ( (sDst.iItemIndexCount > 0) != bSrcArmed )
							continue;
						int iDiff = (sDst.iEndFrame - sDst.iBeginFrame) - iSrcSpan;
						if ( iDiff < 0 ) iDiff = -iDiff;
						int iScore = -iDiff + ((bIsPikeman && IsPikemanTwoHandWeaponEntry( sDst )) ? 500 : 0);
						if ( iScore > iBestScore )
						{
							iBestScore = iScore;
							iBestD = d;
						}
					}
					if ( iBestD >= 0 )
					{
						CopyPikemanAnimMeta( psModel->saModelAnimation[iBestD], sSrc, dwClassBit );
						abDstMatched[iBestD] = true;
						abSrcMatched[s] = true;
						iMatchedCount++;
					}
				}

				// Pass 4: remaining unmatched by iType + closest span (excluding Assassin dagger entries)
				for ( int s = 0; s < iSrcCount; ++s )
				{
					if ( abSrcMatched[s] )
						continue;
					const ModelAnimation & sSrc = psPikemanSrc->saModelAnimation[s];
					if ( sSrc.iType == ANIMATIONTYPE_None || sSrc.iEndFrame <= sSrc.iBeginFrame )
						continue;
					const int iSrcSpan = sSrc.iEndFrame - sSrc.iBeginFrame;
					int iBestD = -1;
					int iBestScore = -1000000;
					for ( int d = 0; d < iOrigCount; ++d )
					{
						if ( abDstMatched[d] )
							continue;
						const ModelAnimation & sDst = psModel->saModelAnimation[d];
						if ( sDst.iType != sSrc.iType || sDst.iEndFrame <= sDst.iBeginFrame )
							continue;
						if ( bIsPikeman && IsAssassinDaggerEntry( sDst ) )
							continue;
						int iDiff = (sDst.iEndFrame - sDst.iBeginFrame) - iSrcSpan;
						if ( iDiff < 0 ) iDiff = -iDiff;
						int iScore = -iDiff + ((bIsPikeman && IsPikemanTwoHandWeaponEntry( sDst )) ? 500 : 0);
						if ( iScore > iBestScore )
						{
							iBestScore = iScore;
							iBestD = d;
						}
					}
					if ( iBestD >= 0 )
					{
						CopyPikemanAnimMeta( psModel->saModelAnimation[iBestD], sSrc, dwClassBit );
						abDstMatched[iBestD] = true;
						abSrcMatched[s] = true;
						iMatchedCount++;
					}
				}
			}

			// Clone any missing Pikeman entries (skills/attacks/essentials) using armed-preferring donors
			for ( int s = 0; s < iSrcCount && psModel->iNumModelAnimation < 512; ++s )
			{
				if ( abSrcMatched[s] )
					continue;
				const ModelAnimation & sSrc = psPikemanSrc->saModelAnimation[s];
				if ( sSrc.iType == ANIMATIONTYPE_None || sSrc.iEndFrame <= sSrc.iBeginFrame )
					continue;
				if ( ((DWORD)sSrc.eClassFlag & dwClassBit) == 0 && sSrc.eClassFlag != 0 )
					continue;

				bool bIsEssential = false;
				for ( int t = 0; t < _countof( saEssentialTypes ); ++t )
				{
					if ( saEssentialTypes[t] == sSrc.iType )
					{
						bIsEssential = true;
						break;
					}
				}
				if ( !bIsEssential )
					continue;

				if ( HasMatchingPikemanEntry( psModel, psModel->iNumModelAnimation, dwClassBit, sSrc ) )
					continue;

				int iDonor = FindBestFrameDonor( psModel, iOrigCount, abDstMatched, dwClassBit, sSrc.iType );
				if ( iDonor < 0 )
					continue;

				ModelAnimation & sNew = psModel->saModelAnimation[psModel->iNumModelAnimation++];
				sNew = psModel->saModelAnimation[iDonor];
				CopyPikemanAnimMeta( sNew, sSrc, dwClassBit );
				iClonedCount++;
			}

			// Only neutralize leftover unmatched Assassin entries if a replacement Pikeman entry exists for that (type, map)
			if ( !bAlreadyCleanPikeman )
			{
				for ( int d = 0; d < iOrigCount; ++d )
				{
					if ( abDstMatched[d] )
						continue;
					ModelAnimation & sDst = psModel->saModelAnimation[d];
					if ( sDst.iType == ANIMATIONTYPE_None || sDst.iEndFrame <= sDst.iBeginFrame )
						continue;
					if ( bIsPikeman && IsAssassinDaggerEntry( sDst ) )
					{
						sDst.eClassFlag = (EAnimationClassFlag)((DWORD)sDst.eClassFlag & ~dwClassBit);
						continue;
					}
					if ( ((DWORD)sDst.eClassFlag & (DWORD)ANIMATIONCLASSFLAG_Assassin) != 0 )
					{
						unsigned int uMap = (unsigned int)sDst.eMapTypeFlag;
						if ( uMap > 2 ) uMap = 0;
						if ( EntryHasAnyTypeAndMap( psModel, psModel->iNumModelAnimation, dwClassBit, sDst.iType, uMap ) )
							sDst.eClassFlag = (EAnimationClassFlag)((DWORD)sDst.eClassFlag & ~dwClassBit);
						else
							sDst.eClassFlag = (EAnimationClassFlag)dwClassBit;
					}
				}
			}

			// Safety net: guarantee universal (iItemIndexCount=0) fallback per essential type using ARMED Pikeman donors
			for ( int t = 0; t < _countof( saEssentialTypes ); ++t )
			{
				EAnimationType eType = saEssentialTypes[t];
				bool bHasUniversalNone = false;
				for ( int i = 0; i < psModel->iNumModelAnimation && i < 512; ++i )
				{
					const ModelAnimation & s = psModel->saModelAnimation[i];
					if ( s.iType != eType || s.iEndFrame <= s.iBeginFrame )
						continue;
					if ( ((DWORD)s.eClassFlag & dwClassBit) != 0 && s.iItemIndexCount == 0 && !HasAnySkillByte( s.uaSkill ) &&
						s.eMapTypeFlag == ModelAnimation::MAPTYPEFLAG_None )
					{
						bHasUniversalNone = true;
						break;
					}
				}
				if ( !bHasUniversalNone && psModel->iNumModelAnimation < 512 )
				{
					int iDonor = FindBestFrameDonor( psModel, iOrigCount, abDstMatched, dwClassBit, eType );
					if ( iDonor >= 0 )
					{
						ModelAnimation & sNew = psModel->saModelAnimation[psModel->iNumModelAnimation++];
						sNew = psModel->saModelAnimation[iDonor];
						sNew.iType = eType;
						sNew.eClassFlag = (EAnimationClassFlag)dwClassBit;
						sNew.iItemIndexCount = 0;
						ZeroMemory( sNew.uaSkill, sizeof( sNew.uaSkill ) );
						sNew.eMapTypeFlag = ModelAnimation::MAPTYPEFLAG_None;
						iClonedCount++;
					}
				}
			}

			char szDone[256] = { 0 };
			STRINGFORMAT( szDone, "PATCH_DONE mode=%s matched=%d cloned=%d finalCount=%d",
				pszMode, iMatchedCount, iClonedCount, psModel->iNumModelAnimation );
			WriteAnimDebugLine( szDone );
			MarkModelPatched( psModel, dwClassBit, bIsM4f, iOrigCount );
			return;
		}

		// =========================================================================
		// CASE B: Shared female armor (e.g. E002.ini -> M6bip.inx) or unpatched .inx
		// NEVER mutate real Assassin (0x0100) entries; clone strictly to dwClassBit.
		// =========================================================================
		int iClonedB = 0;
		if ( bIsPikeman )
		{
			// Clone existing 2H Scythe/Spear/Javelin entries from base female table onto Pikeman dwClassBit
			for ( int i = 0; i < iOrigCount && psModel->iNumModelAnimation < 512; ++i )
			{
				const ModelAnimation & sSrc = psModel->saModelAnimation[i];
				if ( sSrc.iType == ANIMATIONTYPE_None || sSrc.iEndFrame <= sSrc.iBeginFrame )
					continue;
				if ( IsAssassinDaggerEntry( sSrc ) || !IsPikemanTwoHandWeaponEntry( sSrc ) )
					continue;
				if ( ((DWORD)sSrc.eClassFlag & dwClassBit) != 0 )
					continue;
				ModelAnimation sCandidate = sSrc;
				sCandidate.eClassFlag = (EAnimationClassFlag)dwClassBit;
				if ( HasMatchingPikemanEntry( psModel, psModel->iNumModelAnimation, dwClassBit, sCandidate ) )
					continue;
				psModel->saModelAnimation[psModel->iNumModelAnimation++] = sCandidate;
				iClonedB++;
			}
		}
		if ( bIsPikeman && psPikemanSrc != NULL )
		{
			const int iSrcCount = psPikemanSrc->iNumModelAnimation;
			for ( int s = 0; s < iSrcCount && psModel->iNumModelAnimation < 512; ++s )
			{
				const ModelAnimation & sSrc = psPikemanSrc->saModelAnimation[s];
				if ( sSrc.iType != ANIMATIONTYPE_Skill || sSrc.iEndFrame <= sSrc.iBeginFrame )
					continue;
				if ( ((DWORD)sSrc.eClassFlag & dwClassBit) == 0 && sSrc.eClassFlag != 0 )
					continue;
				if ( HasMatchingPikemanEntry( psModel, psModel->iNumModelAnimation, dwClassBit, sSrc ) )
					continue;

				int iDonor = FindBestFrameDonor( psModel, iOrigCount, NULL, dwClassBit, ANIMATIONTYPE_Skill );
				if ( iDonor < 0 )
					continue;

				ModelAnimation & sNew = psModel->saModelAnimation[psModel->iNumModelAnimation++];
				sNew = psModel->saModelAnimation[iDonor];
				CopyPikemanAnimMeta( sNew, sSrc, dwClassBit );
				iClonedB++;
			}
		}

		for ( int t = 0; t < _countof( saEssentialTypes ); ++t )
		{
			EAnimationType eType = saEssentialTypes[t];
			bool bSeenMapFlag[3] = { false, false, false };

			for ( int i = 0; i < iOrigCount; ++i )
			{
				const ModelAnimation & sAnim = psModel->saModelAnimation[i];
				if ( sAnim.iType != eType || sAnim.iEndFrame <= sAnim.iBeginFrame )
					continue;
				if ( ((DWORD)sAnim.eClassFlag & dwClassBit) != 0 && sAnim.iItemIndexCount == 0 )
				{
					unsigned int uMap = (unsigned int)sAnim.eMapTypeFlag;
					if ( uMap > 2 ) uMap = 0;
					bSeenMapFlag[uMap] = true;
				}
			}

			for ( int pass = 0; pass < 4; ++pass )
			{
				for ( int i = 0; i < iOrigCount; ++i )
				{
					const ModelAnimation & sSrc = psModel->saModelAnimation[i];
					if ( sSrc.iType != eType || sSrc.iEndFrame <= sSrc.iBeginFrame )
						continue;
					if ( bIsPikeman && pass < 3 && IsAssassinDaggerEntry( sSrc ) )
						continue;
					if ( pass == 0 && (!bIsPikeman || !IsPikemanTwoHandWeaponEntry( sSrc ) || (eType != ANIMATIONTYPE_Skill && HasAnySkillByte( sSrc.uaSkill ))) )
						continue;
					if ( pass == 1 && (sSrc.iItemIndexCount <= 0 || (eType != ANIMATIONTYPE_Skill && HasAnySkillByte( sSrc.uaSkill ))) )
						continue;
					if ( pass == 2 && sSrc.iItemIndexCount <= 0 )
						continue;
					unsigned int uMap = (unsigned int)sSrc.eMapTypeFlag;
					if ( uMap > 2 ) uMap = 0;
					if ( bSeenMapFlag[uMap] )
						continue;
					bSeenMapFlag[uMap] = true;

					if ( psModel->iNumModelAnimation < 512 )
					{
						ModelAnimation & sDst = psModel->saModelAnimation[psModel->iNumModelAnimation++];
						sDst = sSrc;
						sDst.eClassFlag = (EAnimationClassFlag)dwClassBit;
						sDst.iItemIndexCount = 0;
						if ( eType != ANIMATIONTYPE_Skill )
							ZeroMemory( sDst.uaSkill, sizeof( sDst.uaSkill ) );
						iClonedB++;
					}
				}
			}

			if ( !bSeenMapFlag[0] && (bSeenMapFlag[1] || bSeenMapFlag[2]) && psModel->iNumModelAnimation < 512 )
			{
				int iDonor = FindBestFrameDonor( psModel, iOrigCount, NULL, dwClassBit, eType );
				if ( iDonor >= 0 )
				{
					ModelAnimation & sDst = psModel->saModelAnimation[psModel->iNumModelAnimation++];
					sDst = psModel->saModelAnimation[iDonor];
					sDst.iType = eType;
					sDst.eClassFlag = (EAnimationClassFlag)dwClassBit;
					sDst.iItemIndexCount = 0;
					ZeroMemory( sDst.uaSkill, sizeof( sDst.uaSkill ) );
					sDst.eMapTypeFlag = ModelAnimation::MAPTYPEFLAG_None;
					iClonedB++;
				}
			}
		}

		char szDoneB[256] = { 0 };
		STRINGFORMAT( szDoneB, "PATCH_DONE mode=CASE_B_CLONE cloned=%d finalCount=%d",
			iClonedB, psModel->iNumModelAnimation );
		WriteAnimDebugLine( szDoneB );
		MarkModelPatched( psModel, dwClassBit, bIsM4f, iOrigCount );
	}

	void EnsureCrossGenderAnimations( UnitData * pcUnit )
	{
		if ( !pcUnit )
			return;

		int iClass = (int)pcUnit->sCharacterData.iClass;
		if ( !UnitData::IsMaleCharacterClass( iClass ) )
			return;
		if ( !UnitData::IsFemaleBodyModelPath( pcUnit->sCharacterData.Player.szBodyModel ) )
			return;

		if ( iClass < 1 || iClass > 10 )
			return;

		DWORD dwClassBit = 1u << (iClass - 1);
		ModelData * psBodyA = pcUnit->psBody;
		ModelData * psBodyB = (pcUnit->pcBody != NULL) ? pcUnit->pcBody->psModelData : NULL;

		if ( psBodyA )
			PatchModelAnimationsForMaleClass( pcUnit, psBodyA, dwClassBit );
		if ( psBodyB && psBodyB != psBodyA )
			PatchModelAnimationsForMaleClass( pcUnit, psBodyB, dwClassBit );

		if ( psBodyA && pcUnit->pcBody != NULL && pcUnit->pcBody->psModelData != NULL &&
			(pcUnit->psModelAnimation == NULL || pcUnit->GetAnimation() == ANIMATIONTYPE_None || pcUnit->iEndFrame <= pcUnit->iStartFrame) )
		{
			if ( !pcUnit->Animate( ANIMATIONTYPE_Idle ) )
			{
				for ( int i = 0; i < psBodyA->iNumModelAnimation && i < 512; ++i )
				{
					if ( psBodyA->saModelAnimation[i].iType == ANIMATIONTYPE_Idle &&
						psBodyA->saModelAnimation[i].iEndFrame > psBodyA->saModelAnimation[i].iBeginFrame )
					{
						pcUnit->iAction = i;
						pcUnit->psModelAnimation = &psBodyA->saModelAnimation[i];
						pcUnit->iStartFrame = pcUnit->psModelAnimation->iBeginFrame * 160;
						pcUnit->iEndFrame = pcUnit->psModelAnimation->iEndFrame * 160;
						pcUnit->iFrame = pcUnit->iStartFrame;
						break;
					}
				}
			}
		}

		LogUnitAnimStateIfChanged( pcUnit );
	}

	bool SafeApplyUnitPattern( UnitData * pcUnit, const char * pszBodyModel, const char * pszHeadModel )
	{
		if ( !pcUnit || !pszBodyModel || pszBodyModel[0] == '\0' || !pszHeadModel || pszHeadModel[0] == '\0' )
			return false;

		if ( !ModelFileExists( pszBodyModel ) || !ModelFileExists( pszHeadModel ) )
			return false;

		ECharacterClass eSavedClass = pcUnit->sCharacterData.iClass;
		char szResolvedBody[64] = { 0 };
		CCharacterScreen::ResolveModelPathForClass( (int)eSavedClass, pszBodyModel, szResolvedBody, sizeof( szResolvedBody ) );

		STRINGCOPY( pcUnit->sCharacterData.Player.szBodyModel, szResolvedBody );
		STRINGCOPY( pcUnit->sCharacterData.Player.szHeadModel, pszHeadModel );

		s_bSwappingModel = true;
		pcUnit->bNoMove = TRUE;
		SETPLAYERPATTERN( pcUnit, pcUnit->sCharacterData.Player.szBodyModel, pcUnit->sCharacterData.Player.szHeadModel );
		s_bSwappingModel = false;

		pcUnit->bNoMove = FALSE;
		pcUnit->sCharacterData.iClass = eSavedClass;
		pcUnit->bVisible = TRUE;
		pcUnit->bActive = (pcUnit->pcBody != NULL) ? TRUE : FALSE;
		EnsureCrossGenderAnimations( pcUnit );

		if ( pcUnit->pcBody && pcUnit->pcBody->psModelData )
		{
			pcUnit->Animate( ANIMATIONTYPE_Idle );
			if ( pcUnit->iEndFrame <= pcUnit->iStartFrame || pcUnit->iFrame < pcUnit->iStartFrame || pcUnit->iFrame > pcUnit->iEndFrame )
				pcUnit->iFrame = pcUnit->iStartFrame;
		}

		DWORD dwNow = TICKCOUNT;
		s_dwLastSwapTick = dwNow;

		UnitRenderTrack * pTrack = FindTrack( pcUnit );
		if ( pTrack )
			pTrack->dwLastRenderTick = dwNow;

		UploadTexturesNow();

		return (pcUnit->pcBody != NULL && pcUnit->pcHead != NULL);
	}

	void RestoreMaleStarterForTrack( UnitRenderTrack & sTrack )
	{
		UnitData * pcUnit = sTrack.pcUnit;
		if ( !pcUnit || pcUnit->sCharacterData.szName[0] != '\0' )
			return;

		int iClass = (int)pcUnit->sCharacterData.iClass;
		if ( !UnitData::IsMaleCharacterClass( iClass ) )
			return;

		bool bHasFemale = UnitData::IsFemaleBodyModelPath( pcUnit->sCharacterData.Player.szBodyModel ) ||
			UnitData::IsFemaleHeadModelPath( pcUnit->sCharacterData.Player.szHeadModel );
		if ( !bHasFemale && pcUnit->pcHead != NULL && pcUnit->pcBody != NULL )
			return;

		const char * pszMaleBody = NULL;
		const char * pszMaleHeadFmt = NULL;
		UnitData::GetMaleStarterForClass( iClass, pszMaleBody, pszMaleHeadFmt );

		char szMaleBody[64] = { 0 };
		if ( sTrack.szOriginalBody[0] != '\0' && ModelFileExists( sTrack.szOriginalBody ) )
			STRINGCOPY( szMaleBody, sTrack.szOriginalBody );
		else if ( pszMaleBody && ModelFileExists( pszMaleBody ) )
			STRINGCOPY( szMaleBody, pszMaleBody );

		char szMaleHead[64] = { 0 };
		if ( pszMaleHeadFmt )
		{
			int iFace = (sTrack.iLastFaceIndex >= 1 && sTrack.iLastFaceIndex <= 13)
				? sTrack.iLastFaceIndex
				: ExtractHeadFaceIndex( pcUnit->sCharacterData.Player.szHeadModel );
			BuildHeadPathWithFace( pszMaleHeadFmt, iFace, szMaleHead, sizeof( szMaleHead ) );
		}
		if ( szMaleHead[0] == '\0' && sTrack.szOriginalHead[0] != '\0' && ModelFileExists( sTrack.szOriginalHead ) )
			STRINGCOPY( szMaleHead, sTrack.szOriginalHead );

		SafeApplyUnitPattern( pcUnit, szMaleBody, szMaleHead );
	}

	void RestoreMaleStarterForClass( ECharacterClass eTargetClass )
	{
		if ( eTargetClass == CHARACTERCLASS_None )
			return;

		for ( size_t i = 0; i < s_vTrackedUnits.size(); ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( pcUnit && pcUnit->sCharacterData.szName[0] == '\0' && pcUnit->sCharacterData.iClass == eTargetClass )
			{
				RestoreMaleStarterForTrack( s_vTrackedUnits[i] );
			}
		}
	}

	void UpdateGenderPreview( bool bForceSwap )
	{
		DWORD dwNow = TICKCOUNT;
		int iNamedVisibleCount = 0;
		int iUnnamedRenderedCount = 0;
		int iActiveClassRenderedCount = 0;

		UnitData * pcFrontUnnamed = NULL;
		UnitData * pcActiveClassBest = NULL;

		for ( size_t i = 0; i < s_vTrackedUnits.size(); ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( !pcUnit )
				continue;

			// Apply pending female model if newly created character appears in character select lineup
			if ( s_szPendingFemaleChar[0] != '\0' &&
				pcUnit->sCharacterData.szName[0] != '\0' &&
				pcUnit->sCharacterData.iClass == s_ePendingFemaleClass &&
				STRINGCOMPAREI( pcUnit->sCharacterData.szName, s_szPendingFemaleChar ) )
			{
				if ( !STRINGCOMPAREI( pcUnit->sCharacterData.Player.szBodyModel, s_szPendingFemaleBody ) ||
					!STRINGCOMPAREI( pcUnit->sCharacterData.Player.szHeadModel, s_szPendingFemaleHead ) )
				{
					SafeApplyUnitPattern( pcUnit, s_szPendingFemaleBody, s_szPendingFemaleHead );
				}
			}

			CaptureOriginalMalePaths( s_vTrackedUnits[i] );

			bool bRecentRender = (s_vTrackedUnits[i].dwLastRenderTick != 0) && ((dwNow - s_vTrackedUnits[i].dwLastRenderTick) <= 450);
			bool bHasClass = (pcUnit->sCharacterData.iClass >= CHARACTERCLASS_Fighter && pcUnit->sCharacterData.iClass <= CHARACTERCLASS_Shaman);
			if ( !bHasClass )
				continue;

			if ( pcUnit->sCharacterData.szName[0] != '\0' )
			{
				if ( pcUnit->bVisible && pcUnit->bActive )
					iNamedVisibleCount++;
				continue;
			}

			if ( bRecentRender && pcUnit->bVisible && pcUnit->bActive )
			{
				iUnnamedRenderedCount++;
				if ( IsUnitBetterCandidate( pcUnit, pcFrontUnnamed ) )
					pcFrontUnnamed = pcUnit;

				if ( s_eActiveMaleClass != CHARACTERCLASS_None && pcUnit->sCharacterData.iClass == s_eActiveMaleClass )
				{
					iActiveClassRenderedCount++;
					if ( IsUnitBetterCandidate( pcUnit, pcActiveClassBest ) )
						pcActiveClassBest = pcUnit;
				}
			}
		}

		// No unnamed creation models rendered right now
		if ( iUnnamedRenderedCount == 0 )
		{
			// Only reset toggle once genuinely back on Character Select (avoid wiping during Select Class -> Select Face -> Create transitions)
			if ( iNamedVisibleCount > 0 && s_dwLastUnnamedRenderTick != 0 && (dwNow - s_dwLastUnnamedRenderTick) > 1800 && s_szPendingFemaleChar[0] == '\0' )
			{
				ClearActiveToggleState();
			}
			return;
		}

		s_dwLastUnnamedRenderTick = dwNow;

		// Pick the active creation character across both Select Class and Select Face
		UnitData * pcChosen = NULL;
		if ( iUnnamedRenderedCount == 1 )
		{
			pcChosen = pcFrontUnnamed;
		}
		else if ( s_eActiveMaleClass != CHARACTERCLASS_None && iActiveClassRenderedCount > 0 && pcActiveClassBest != NULL )
		{
			int iFrontH = GetUnitRectHeight( pcFrontUnnamed );
			int iActiveH = GetUnitRectHeight( pcActiveClassBest );
			int iFrontZ = pcFrontUnnamed ? pcFrontUnnamed->sRenderPoint.iZ : 0;
			int iActiveZ = pcActiveClassBest ? pcActiveClassBest->sRenderPoint.iZ : 0;
			EAnimationType eFrontAnim = pcFrontUnnamed ? pcFrontUnnamed->GetAnimation() : ANIMATIONTYPE_None;
			bool bFrontFlourish = (eFrontAnim == ANIMATIONTYPE_Attack || eFrontAnim == ANIMATIONTYPE_Skill);
			bool bCloserZ = (iFrontZ > 0 && iActiveZ > 0 && iFrontZ < ((iActiveZ * 92) / 100));
			bool bTallerH = (iFrontH > 80 && iFrontH > ((iActiveH * 114) / 100));
			bool bSwitchedToDifferentClass = (pcFrontUnnamed != NULL) &&
				(pcFrontUnnamed->sCharacterData.iClass != s_eActiveMaleClass) &&
				(bCloserZ || bTallerH || bFrontFlourish);

			pcChosen = bSwitchedToDifferentClass ? pcFrontUnnamed : pcActiveClassBest;
		}
		else
		{
			pcChosen = pcFrontUnnamed;
		}

		// Native Female class or invalid unit -> restore previous male preview if any and hide toggle
		if ( !pcChosen || !UnitData::IsMaleCharacterClass( (int)pcChosen->sCharacterData.iClass ) )
		{
			if ( s_bCreateFemale && s_eActiveMaleClass != CHARACTERCLASS_None )
				RestoreMaleStarterForClass( s_eActiveMaleClass );
			ClearActiveToggleState();
			return;
		}

		// User switched to a different Male class -> restore previous class and reset toggle to Male
		if ( s_eActiveMaleClass != CHARACTERCLASS_None && s_eActiveMaleClass != pcChosen->sCharacterData.iClass )
		{
			if ( s_bCreateFemale )
				RestoreMaleStarterForClass( s_eActiveMaleClass );

			s_bCreateFemale = false;
			s_bSwapBlocked = false;
			s_iDesiredFaceIndex = 1;
			s_szActiveFemaleBody[0] = '\0';
			s_szActiveFemaleHead[0] = '\0';
		}

		const char * pszStarterBody = NULL;
		const char * pszDefaultBody = NULL;
		const char * pszHeadFmt = NULL;
		int iFemClass = 0;
		const char * pszLabel = NULL;
		if ( !UnitData::GetFemaleBaseForMaleClass( (int)pcChosen->sCharacterData.iClass, pszStarterBody, pszDefaultBody, pszHeadFmt, iFemClass, pszLabel ) )
		{
			ClearActiveToggleState();
			return;
		}

		s_bCanToggleFemale = true;
		s_eActiveMaleClass = pcChosen->sCharacterData.iClass;
		s_pcActiveCreationUnit = pcChosen;
		if ( pszLabel )
			STRINGCOPY( s_szActiveFemaleLabel, pszLabel );

		// Collect all recently rendered unnamed units matching the active male class (handles Select Face giant + small models)
		UnitRenderTrack * apTracks[16] = { 0 };
		int iTargetCount = 0;
		for ( size_t i = 0; i < s_vTrackedUnits.size() && iTargetCount < 16; ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( !pcUnit || pcUnit->sCharacterData.szName[0] != '\0' )
				continue;
			if ( pcUnit->sCharacterData.iClass != s_eActiveMaleClass )
				continue;

			bool bRecentRender = (s_vTrackedUnits[i].dwLastRenderTick != 0) && ((dwNow - s_vTrackedUnits[i].dwLastRenderTick) <= 1500);
			if ( bRecentRender || pcUnit == pcChosen )
			{
				apTracks[iTargetCount++] = &s_vTrackedUnits[i];
			}
		}

		// Track latest male face index selected by user in HoLogin
		for ( int i = 0; i < iTargetCount; ++i )
		{
			UnitData * pcTarget = apTracks[i]->pcUnit;
			if ( pcTarget && pcTarget->sCharacterData.Player.szHeadModel[0] != '\0' &&
				!UnitData::IsFemaleHeadModelPath( pcTarget->sCharacterData.Player.szHeadModel ) )
			{
				int iFace = ExtractHeadFaceIndex( pcTarget->sCharacterData.Player.szHeadModel );
				s_iDesiredFaceIndex = iFace;
				apTracks[i]->iLastFaceIndex = iFace;
			}
		}

		if ( !s_bCreateFemale )
		{
			s_szActiveFemaleBody[0] = '\0';
			s_szActiveFemaleHead[0] = '\0';
			if ( bForceSwap )
			{
				for ( int i = 0; i < iTargetCount; ++i )
					RestoreMaleStarterForTrack( *apTracks[i] );
			}
			return;
		}

		char szTargetBody[64] = { 0 };
		char szTargetHead[64] = { 0 };
		BuildStarterBodyPath( pszStarterBody, pszDefaultBody, szTargetBody, sizeof( szTargetBody ) );
		{
			char szResolvedBody[64] = { 0 };
			CCharacterScreen::ResolveModelPathForClass( (int)s_eActiveMaleClass, szTargetBody, szResolvedBody, sizeof( szResolvedBody ) );
			if ( szResolvedBody[0] != '\0' && ModelFileExists( szResolvedBody ) )
				STRINGCOPY( szTargetBody, szResolvedBody );
		}
		BuildHeadPathWithFace( pszHeadFmt, s_iDesiredFaceIndex, szTargetHead, sizeof( szTargetHead ) );

		if ( szTargetBody[0] == '\0' || szTargetHead[0] == '\0' )
		{
			s_bCreateFemale = false;
			s_bSwapBlocked = true;
			s_szActiveFemaleBody[0] = '\0';
			s_szActiveFemaleHead[0] = '\0';
			STRINGFORMAT( s_szGenderStatus, "Modelo femenino no encontrado en tmABCD (%s)", pszStarterBody ? pszStarterBody : "?" );
			s_dwGenderStatusTick = dwNow;
			WriteAnimDebugLine( s_szGenderStatus );
			return;
		}

		STRINGCOPY( s_szActiveFemaleBody, szTargetBody );
		STRINGCOPY( s_szActiveFemaleHead, szTargetHead );

		if ( s_bSwapBlocked && !bForceSwap )
			return;

		bool bAnyNeedsSwap = false;
		for ( int i = 0; i < iTargetCount; ++i )
		{
			UnitData * pcTarget = apTracks[i]->pcUnit;
			if ( !pcTarget )
				continue;

			if ( !STRINGCOMPAREI( pcTarget->sCharacterData.Player.szBodyModel, szTargetBody ) ||
				!STRINGCOMPAREI( pcTarget->sCharacterData.Player.szHeadModel, szTargetHead ) ||
				pcTarget->pcBody == NULL ||
				pcTarget->pcHead == NULL )
			{
				bAnyNeedsSwap = true;
				break;
			}
		}

		if ( bAnyNeedsSwap && (bForceSwap || (dwNow - s_dwLastSwapTick) >= 250) )
		{
			s_bSwapBlocked = false;
			bool bChosenOk = true;
			for ( int i = 0; i < iTargetCount; ++i )
			{
				UnitData * pcTarget = apTracks[i]->pcUnit;
				if ( !pcTarget )
					continue;

				bool bTargetNeedsSwap = !STRINGCOMPAREI( pcTarget->sCharacterData.Player.szBodyModel, szTargetBody ) ||
					!STRINGCOMPAREI( pcTarget->sCharacterData.Player.szHeadModel, szTargetHead ) ||
					pcTarget->pcBody == NULL ||
					pcTarget->pcHead == NULL;

				if ( !bTargetNeedsSwap )
					continue;

				bool bApplied = SafeApplyUnitPattern( pcTarget, szTargetBody, szTargetHead );
				if ( !bApplied && s_eActiveMaleClass == CHARACTERCLASS_Pikeman )
				{
					// Automatic fallback chain if Ce001_m4f.ini fails to load head/body cleanly
					static const char * apszPikeFallbacks[] = {
						"char\\tmABCD\\Ce001.ini",
						"char\\tmABCD\\E001_m4f.ini",
						"char\\tmABCD\\E001.ini"
					};
					for ( int f = 0; f < _countof( apszPikeFallbacks ); ++f )
					{
						if ( !STRINGCOMPAREI( apszPikeFallbacks[f], szTargetBody ) && ModelFileExists( apszPikeFallbacks[f] ) &&
							SafeApplyUnitPattern( pcTarget, apszPikeFallbacks[f], szTargetHead ) )
						{
							STRINGCOPY( szTargetBody, apszPikeFallbacks[f] );
							STRINGCOPY( s_szActiveFemaleBody, szTargetBody );
							bApplied = true;
							break;
						}
					}
				}

				if ( !bApplied && pcTarget == pcChosen )
				{
					bChosenOk = false;
					break;
				}
			}

			if ( !bChosenOk )
			{
				STRINGFORMAT( s_szGenderStatus, "Error cargando modelo '%s' + '%s'", szTargetBody, szTargetHead );
				s_dwGenderStatusTick = dwNow;
				WriteAnimDebugLine( s_szGenderStatus );
				s_bCreateFemale = false;
				s_bSwapBlocked = true;
				s_szActiveFemaleBody[0] = '\0';
				s_szActiveFemaleHead[0] = '\0';
				RestoreMaleStarterForClass( s_eActiveMaleClass );
			}
			else
			{
				STRINGFORMAT( s_szGenderStatus, "%s activa (%s)",
					(s_eActiveMaleClass == CHARACTERCLASS_Pikeman) ? "PIKEGIRL" : "Base Femenina",
					szTargetBody );
				s_dwGenderStatusTick = dwNow;
			}
		}
	}
}

CCharacterScreen::CCharacterScreen()
{
	ResetPreviewTracking();
	CALLT_WITH_ARG1( 0x005881A0, GetThis(), TRUE );
}

CCharacterScreen::~CCharacterScreen()
{
	ResetPreviewTracking();
	CALLT( 0x00589530, GetThis() );
}

BOOL CCharacterScreen::Init()
{
	CLoginScreen::MarkSoloAutoLoginDone();
	ResetPreviewTracking();

	CALLT( 0x005882F0, GetThis() );

	Sky::GetInstance()->SetSky( 128 );

	//Store account name
	INI::CReader cReader ( "game.ini" );

	if ( (char *)0x39033E8 )
	{
		cReader.WriteString ( "Game", "LastAccount", (char *)0x39033E8 );
	}

	//Get server name
	char szServerName[64] = { 0 };
	STRINGFORMAT ( szServerName, "%s", (char *)( 0x038FEF40 + ( ( *(int *)0x4B06960 - 1 ) * 0x68 ) ) );
	DEBUG ( "CWorldScreen::Init(). SERVER NAME = %s", szServerName );
	Game::DeleteClanTag ( szServerName );

	return TRUE;
}

void CCharacterScreen::Shutdown()
{
	ResetPreviewTracking();
}

void CCharacterScreen::Render3D()
{
	Sky::Draw( 0, 0, 0, 0, 0, 0 );

	CALLT( 0x00589620, GetThis() );
}

	static char s_szPendingDeleteChar[32] = { 0 };
	static DWORD s_dwPendingDeleteTick = 0;
	static char s_szServerUserID[32] = { 0 };
	static char s_szServerCharNames[6][32] = { 0 };
	static int s_iServerCharCount = 0;
	static bool s_bHasServerCharList = false;
	static std::vector<std::string> s_vDeletedNames;
	static char s_szDeleteStatus[128] = { 0 };
	static DWORD s_dwDeleteStatusTick = 0;

	bool IsInDeletedList( const char * pszName )
	{
		if ( !pszName || pszName[0] == '\0' )
			return false;
		for ( size_t i = 0; i < s_vDeletedNames.size(); ++i )
		{
			if ( STRINGCOMPAREI( s_vDeletedNames[i].c_str(), pszName ) )
				return true;
		}
		return false;
	}

	Rectangle2D GetDeleteButtonRect( int iIndex )
	{
		return Rectangle2D( 18, 86 + (iIndex * 32), 210, 26 );
	}

	bool IsValidPrintableCharName( const char * pszName )
	{
		if ( !pszName || pszName[0] == '\0' )
			return false;

		int iLen = 0;
		for ( ; iLen < 31 && pszName[iLen] != '\0'; ++iLen )
		{
			unsigned char c = (unsigned char)pszName[iLen];
			if ( c < 0x20 || c > 0x7E )
				return false;
		}
		return (iLen >= 2 && iLen <= 20 && pszName[iLen] == '\0');
	}

	int CollectNamedCharacters( char szOutNames[12][32] )
	{
		int iCount = 0;

		// Primary source: real 6-slot character list from PKTHDR_UserInfo (no guessed EXE offsets)
		if ( s_bHasServerCharList )
		{
			for ( int i = 0; i < s_iServerCharCount && i < 6 && iCount < 12; ++i )
			{
				if ( !IsValidPrintableCharName( s_szServerCharNames[i] ) )
					continue;
				if ( IsInDeletedList( s_szServerCharNames[i] ) )
					continue;
				STRINGCOPY( szOutNames[iCount], s_szServerCharNames[i] );
				iCount++;
			}
			return iCount;
		}

		// Fallback only before first PKTHDR_UserInfo is intercepted
		for ( size_t i = 0; i < s_vTrackedUnits.size() && iCount < 12; ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( !pcUnit || !pcUnit->bVisible )
				continue;
			if ( !IsValidPrintableCharName( pcUnit->sCharacterData.szName ) )
				continue;
			if ( IsInDeletedList( pcUnit->sCharacterData.szName ) )
				continue;

			bool bDup = false;
			for ( int j = 0; j < iCount; ++j )
			{
				if ( STRINGCOMPAREI( szOutNames[j], pcUnit->sCharacterData.szName ) )
				{
					bDup = true;
					break;
				}
			}
			if ( !bDup )
			{
				STRINGCOPY( szOutNames[iCount], pcUnit->sCharacterData.szName );
				iCount++;
			}
		}
		return iCount;
	}

	void WriteDeleteDebugLog( const char * pszMsg )
	{
		if ( !pszMsg || pszMsg[0] == '\0' )
			return;
		FILE * pLog = NULL;
		if ( fopen_s( &pLog, "delete_debug.log", "a" ) == 0 && pLog )
		{
			fprintf( pLog, "[%lu] %s\n", (unsigned long)TICKCOUNT, pszMsg );
			fclose( pLog );
		}
	}

	void SendDirectDeleteCharacter( const char * pszCharName )
	{
		if ( !pszCharName || pszCharName[0] == '\0' )
			return;

		if ( !SOCKETL )
		{
			STRINGFORMAT( s_szDeleteStatus, "ERROR: Sin conexion Login (SOCKETL=NULL)" );
			s_dwDeleteStatusTick = TICKCOUNT;
			WriteDeleteDebugLog( "SendDirectDeleteCharacter FAILED: SOCKETL is NULL" );
			return;
		}

		PacketDeleteCharacter sPkt;
		ZeroMemory( &sPkt, sizeof( sPkt ) );
		sPkt.iLength = sizeof( PacketDeleteCharacter );
		sPkt.iHeader = PKTHDR_DeleteCharacter;
		if ( s_szServerUserID[0] != '\0' )
			STRINGCOPY( sPkt.szUserID, s_szServerUserID );
		else
			STRINGCOPY( sPkt.szUserID, (char *)0x39033E8 );
		STRINGCOPY( sPkt.szCharname, pszCharName );
		BOOL bSent = SENDPACKETL( &sPkt );

		char szLog[192] = { 0 };
		STRINGFORMAT( szLog, "SendDelete char='%s' user='%s' pktLen=%d sent=%d hasList=%d",
			sPkt.szCharname, sPkt.szUserID, sPkt.iLength, (int)bSent, (int)s_bHasServerCharList );
		WriteDeleteDebugLog( szLog );

		if ( !bSent )
		{
			STRINGFORMAT( s_szDeleteStatus, "ERROR: Fallo envio borrado (%s)", pszCharName );
			s_dwDeleteStatusTick = TICKCOUNT;
			return;
		}

		if ( !IsInDeletedList( pszCharName ) )
			s_vDeletedNames.push_back( pszCharName );

		STRINGFORMAT( s_szDeleteStatus, "Borrado enviado: %s (user=%s)", pszCharName, sPkt.szUserID );
		s_dwDeleteStatusTick = TICKCOUNT;

		// Hide deleted unit locally immediately
		for ( size_t i = 0; i < s_vTrackedUnits.size(); ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( pcUnit && STRINGCOMPAREI( pcUnit->sCharacterData.szName, pszCharName ) )
			{
				pcUnit->bVisible = FALSE;
				pcUnit->bActive = FALSE;
				s_vTrackedUnits[i].pcUnit = NULL;
			}
		}
	}

void CCharacterScreen::Render2D()
{
	// Panel de borrado directo (evita el bloqueo HTTP de ClanSystem en Game.exe)
	if ( !s_bCanToggleFemale )
	{
		char szNames[12][32] = { 0 };
		int iCount = CollectNamedCharacters( szNames );
		if ( s_szDeleteStatus[0] != '\0' && (TICKCOUNT - s_dwDeleteStatusTick) < 8000 )
		{
			RECT rcMsg{ 18, 36, 420, 58 };
			FONTHANDLER->Draw( 0, rcMsg, s_szDeleteStatus, DT_LEFT | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 255, 225, 135 ) );
		}

		if ( iCount > 0 )
		{
			RECT rcTitle{ 18, 60, 360, 82 };
			const char * pszHdr = FormatString( "Borrar PJ (2 clics) [%d | Login=%s]:", iCount, SOCKETL ? "OK" : "OFF" );
			FONTHANDLER->Draw( 0, rcTitle, pszHdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 255, 190, 190 ) );

			DWORD dwNow = TICKCOUNT;
			if ( s_szPendingDeleteChar[0] != '\0' && (dwNow - s_dwPendingDeleteTick) > 5000 )
				s_szPendingDeleteChar[0] = '\0';

			for ( int i = 0; i < iCount; ++i )
			{
				Rectangle2D rDel = GetDeleteButtonRect( i );
				bool bHover = rDel.Inside( MOUSEHANDLER->GetPosition() ) ? true : false;
				bool bArmed = (s_szPendingDeleteChar[0] != '\0' && STRINGCOMPAREI( s_szPendingDeleteChar, szNames[i] ));

				DWORD dwBg = bArmed
					? (bHover ? D3DCOLOR_ARGB( 240, 175, 25, 25 ) : D3DCOLOR_ARGB( 225, 145, 20, 20 ))
					: (bHover ? D3DCOLOR_ARGB( 228, 68, 30, 30 ) : D3DCOLOR_ARGB( 200, 36, 20, 20 ));
				DWORD dwBorder = bArmed ? D3DCOLOR_ARGB( 255, 255, 120, 120 ) : D3DCOLOR_ARGB( 255, 180, 90, 90 );

				GRAPHICENGINE->DrawRectangle2D( rDel, dwBg );
				GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rDel.iX, rDel.iY, rDel.iWidth, 1 ), dwBorder );
				GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rDel.iX, rDel.iY + rDel.iHeight - 1, rDel.iWidth, 1 ), dwBorder );
				GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rDel.iX, rDel.iY, 1, rDel.iHeight ), dwBorder );
				GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rDel.iX + rDel.iWidth - 1, rDel.iY, 1, rDel.iHeight ), dwBorder );

				const char * pszLabel = bArmed
					? FormatString( "CONFIRMAR borrar: %s", szNames[i] )
					: FormatString( "[X] %s", szNames[i] );
				RECT rcTxt{ rDel.iX + 8, rDel.iY, rDel.iX + rDel.iWidth - 8, rDel.iY + rDel.iHeight };
				FONTHANDLER->Draw( 0, rcTxt, pszLabel, DT_LEFT | DT_VCENTER | DT_SINGLELINE, bArmed ? D3DCOLOR_ARGB( 255, 255, 240, 180 ) : D3DCOLOR_ARGB( 255, 240, 210, 210 ) );
			}
		}
	}

	if ( !s_bCanToggleFemale || s_eActiveMaleClass == CHARACTERCLASS_None )
		return;

	Rectangle2D rBox = GetGenderButtonRect();
	bool bHover = rBox.Inside( MOUSEHANDLER->GetPosition() ) ? true : false;
	bool bIsPikeman = (s_eActiveMaleClass == CHARACTERCLASS_Pikeman);

	DWORD dwBg = s_bCreateFemale
		? (bHover ? D3DCOLOR_ARGB( 232, 120, 36, 82 ) : D3DCOLOR_ARGB( 218, 92, 26, 62 ))
		: (bHover ? D3DCOLOR_ARGB( 232, 46, 54, 76 ) : D3DCOLOR_ARGB( 218, 24, 28, 38 ));
	DWORD dwBorder = s_bCreateFemale
		? (bHover ? D3DCOLOR_ARGB( 255, 255, 175, 220 ) : D3DCOLOR_ARGB( 255, 230, 125, 185 ))
		: (bHover ? D3DCOLOR_ARGB( 255, 240, 200, 115 ) : D3DCOLOR_ARGB( 255, 175, 145, 95 ));

	GRAPHICENGINE->DrawRectangle2D( rBox, dwBg );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX, rBox.iY, rBox.iWidth, 1 ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX, rBox.iY + rBox.iHeight - 1, rBox.iWidth, 1 ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX, rBox.iY, 1, rBox.iHeight ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX + rBox.iWidth - 1, rBox.iY, 1, rBox.iHeight ), dwBorder );

	const char * pszLine1 = bIsPikeman
		? (s_bCreateFemale ? "CLASE: PIKEGIRL [ACTIVA]" : "CREAR PIKEGIRL [Desactivada]")
		: (s_bCreateFemale ? "Genero [F8]: FEMENINO (Activo)" : "Genero [F8]: Masculino");
	const char * pszLine2 = bIsPikeman
		? (s_bCreateFemale
			? "Modelo Asesina + Skills Pikeman 2H | Click o [F8] = Masculino"
			: "Click aqui o pulsa [F8] para activar Pikegirl (Asesina)")
		: (s_bCreateFemale
			? FormatString( "Base: %s - Click o [F8] para volver a Masculino", s_szActiveFemaleLabel[0] ? s_szActiveFemaleLabel : "Femenina" )
			: FormatString( "Click o [F8] para usar base femenina (%s)", s_szActiveFemaleLabel[0] ? s_szActiveFemaleLabel : "Femenina" ));

	RECT rcTop{ rBox.iX, rBox.iY + 5, rBox.iX + rBox.iWidth, rBox.iY + 23 };
	RECT rcSub{ rBox.iX, rBox.iY + 24, rBox.iX + rBox.iWidth, rBox.iY + 43 };

	FONTHANDLER->Draw( 0, rcTop, pszLine1, DT_CENTER | DT_VCENTER | DT_SINGLELINE, s_bCreateFemale ? D3DCOLOR_ARGB( 255, 255, 215, 235 ) : D3DCOLOR_ARGB( 255, 245, 235, 200 ) );
	FONTHANDLER->Draw( 0, rcSub, pszLine2, DT_CENTER | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 210, 215, 225 ) );

	if ( s_szGenderStatus[0] != '\0' && (TICKCOUNT - s_dwGenderStatusTick) < 6000 )
	{
		RECT rcStat{ rBox.iX - 40, rBox.iY + rBox.iHeight + 4, rBox.iX + rBox.iWidth + 40, rBox.iY + rBox.iHeight + 22 };
		FONTHANDLER->Draw( 0, rcStat, s_szGenderStatus, DT_CENTER | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 255, 230, 140 ) );
	}
}

EScreen CCharacterScreen::Frame()
{
	DWORD dwRet = CALLT( 0x00588710, GetThis() );
	CALLT( 0x00589500, GetThis() );

	bool bF8Down = (GetAsyncKeyState( VK_F8 ) & 0x8000) != 0;
	if ( bF8Down && !s_bPrevF8Down && s_bCanToggleFemale && s_eActiveMaleClass != CHARACTERCLASS_None )
	{
		s_bCreateFemale = !s_bCreateFemale;
		s_bSwapBlocked = false;
		UpdateGenderPreview( true );
	}
	s_bPrevF8Down = bF8Down;

	UpdateGenderPreview( false );

	SOCKETGAME->PingConnections();

	if ( dwRet == 1 )
	{
		if ( bLoadingTime )
		{
			return SCREEN_World;
		}
	}

	if ( dwRet == 2 )
		return SCREEN_Login;

	if ( dwRet == 3 )
	{
		bLoadingTime = TRUE;
	}

	return SCREEN_Character;
}

void CCharacterScreen::OnMouseMove( CMouse * pcMouse )
{
}

BOOL CCharacterScreen::OnMouseClick( CMouse * pcMouse )
{
	if ( pcMouse && pcMouse->GetEvent() == EMouseEvent::ClickDownL && !s_bCanToggleFemale )
	{
		char szNames[12][32] = { 0 };
		int iCount = CollectNamedCharacters( szNames );
		for ( int i = 0; i < iCount; ++i )
		{
			Rectangle2D rDel = GetDeleteButtonRect( i );
			if ( rDel.Inside( pcMouse->GetPosition() ) )
			{
				if ( s_szPendingDeleteChar[0] != '\0' && STRINGCOMPAREI( s_szPendingDeleteChar, szNames[i] ) )
				{
					SendDirectDeleteCharacter( szNames[i] );
					s_szPendingDeleteChar[0] = '\0';
				}
				else
				{
					STRINGCOPY( s_szPendingDeleteChar, szNames[i] );
					s_dwPendingDeleteTick = TICKCOUNT;
				}
				return TRUE;
			}
		}
	}

	if ( s_bCanToggleFemale && s_eActiveMaleClass != CHARACTERCLASS_None && pcMouse && pcMouse->GetEvent() == EMouseEvent::ClickDownL )
	{
		Rectangle2D rBox = GetGenderButtonRect();
		if ( rBox.Inside( pcMouse->GetPosition() ) )
		{
			s_bCreateFemale = !s_bCreateFemale;
			s_bSwapBlocked = false;
			UpdateGenderPreview( true );
			return TRUE;
		}
	}

	return 0;
}

void CCharacterScreen::OnUnitDataInit( UnitData * pcUnit )
{
	if ( !pcUnit || s_bSwappingModel || !GAMESCREEN || GAMESCREEN->GetActiveScreenType() != SCREEN_Character )
		return;

	UnitRenderTrack * pTrack = FindTrack( pcUnit );
	if ( pTrack )
	{
		pTrack->dwLastRenderTick = 0;
		pTrack->szOriginalBody[0] = '\0';
		pTrack->szOriginalHead[0] = '\0';
		pTrack->iLastFaceIndex = 1;
		return;
	}

	UnitRenderTrack sTrack{};
	sTrack.pcUnit = pcUnit;
	sTrack.dwLastRenderTick = 0;
	sTrack.iLastFaceIndex = 1;
	s_vTrackedUnits.push_back( sTrack );
}

void CCharacterScreen::OnUnitRender( UnitData * pcUnit )
{
	if ( !pcUnit )
		return;

	if ( pcUnit->psBody != NULL && pcUnit->pcBody != NULL && pcUnit->pcBody->psModelData != NULL &&
		(pcUnit == UNITDATA || pcUnit->sCharacterData.iType == CHARACTERTYPE_Player || pcUnit->PkMode_CharState == CHARACTERTYPE_Player) )
	{
		EnsureCrossGenderAnimations( pcUnit );
	}

	if ( !GAMESCREEN || GAMESCREEN->GetActiveScreenType() != SCREEN_Character )
		return;

	if ( IsInDeletedList( pcUnit->sCharacterData.szName ) )
	{
		pcUnit->bVisible = FALSE;
		pcUnit->bActive = FALSE;
		return;
	}

	DWORD dwNow = TICKCOUNT;
	UnitRenderTrack * pTrack = FindTrack( pcUnit );
	if ( pTrack )
	{
		pTrack->dwLastRenderTick = dwNow;
		CaptureOriginalMalePaths( *pTrack );
		return;
	}

	UnitRenderTrack sTrack{};
	sTrack.pcUnit = pcUnit;
	sTrack.dwLastRenderTick = dwNow;
	sTrack.iLastFaceIndex = 1;
	CaptureOriginalMalePaths( sTrack );
	s_vTrackedUnits.push_back( sTrack );
}

void CCharacterScreen::OnUnitFree( UnitData * pcUnit )
{
	if ( !pcUnit || s_bSwappingModel )
		return;

	for ( size_t i = 0; i < s_vTrackedUnits.size(); ++i )
	{
		if ( s_vTrackedUnits[i].pcUnit == pcUnit )
		{
			s_vTrackedUnits.erase( s_vTrackedUnits.begin() + i );
			break;
		}
	}

	if ( s_pcActiveCreationUnit == pcUnit )
		s_pcActiveCreationUnit = NULL;
}

void CCharacterScreen::OnSendCreateCharacter( const char * pszCharName )
{
	s_szPendingFemaleChar[0] = '\0';
	s_ePendingFemaleClass = CHARACTERCLASS_None;
	s_szPendingFemaleBody[0] = '\0';
	s_szPendingFemaleHead[0] = '\0';
	s_iPendingStableChecks = 0;

	if ( !s_bCreateFemale || !pszCharName || pszCharName[0] == '\0' )
		return;

	if ( !UnitData::IsMaleCharacterClass( (int)s_eActiveMaleClass ) )
		return;

	char szBody[64] = { 0 };
	char szHead[64] = { 0 };
	if ( s_szActiveFemaleBody[0] != '\0' && s_szActiveFemaleHead[0] != '\0' )
	{
		STRINGCOPY( szBody, s_szActiveFemaleBody );
		STRINGCOPY( szHead, s_szActiveFemaleHead );
	}
	else
	{
		const char * pszStarterBody = NULL;
		const char * pszDefaultBody = NULL;
		const char * pszHeadFmt = NULL;
		int iFemClass = 0;
		const char * pszLabel = NULL;
		if ( UnitData::GetFemaleBaseForMaleClass( (int)s_eActiveMaleClass, pszStarterBody, pszDefaultBody, pszHeadFmt, iFemClass, pszLabel ) )
		{
			BuildStarterBodyPath( pszStarterBody, pszDefaultBody, szBody, sizeof( szBody ) );
			BuildHeadPathWithFace( pszHeadFmt, s_iDesiredFaceIndex, szHead, sizeof( szHead ) );
		}
	}

	if ( szBody[0] == '\0' || szHead[0] == '\0' )
		return;

	STRINGCOPY( s_szPendingFemaleChar, pszCharName );
	s_ePendingFemaleClass = s_eActiveMaleClass;
	STRINGCOPY( s_szPendingFemaleBody, szBody );
	STRINGCOPY( s_szPendingFemaleHead, szHead );

	char szCreateLog[192] = { 0 };
	STRINGFORMAT( szCreateLog, "CREATE_FEMALE char='%s' class=%d body='%s' head='%s'",
		s_szPendingFemaleChar, (int)s_ePendingFemaleClass, s_szPendingFemaleBody, s_szPendingFemaleHead );
	WriteAnimDebugLine( szCreateLog );
}

void CCharacterScreen::OnCreateCharacterResult( BOOL bSuccess )
{
	if ( !bSuccess )
	{
		s_szPendingFemaleChar[0] = '\0';
		s_ePendingFemaleClass = CHARACTERCLASS_None;
		s_szPendingFemaleBody[0] = '\0';
		s_szPendingFemaleHead[0] = '\0';
	}
}

void CCharacterScreen::OnSendSaveDataChunk0( void * pPacket )
{
	if ( s_szPendingFemaleChar[0] == '\0' || !pPacket )
		return;

	PacketSaveData * psSave = (PacketSaveData *)pPacket;
	if ( psSave->iCount != 0 )
		return;

	const int iMinRecordHeaderSize = (int)(sizeof( Packet ) + 8 + sizeof( CharacterData ));
	if ( psSave->iDataSize < iMinRecordHeaderSize )
		return;

	PacketCharacterRecordData * psRec = (PacketCharacterRecordData *)psSave->szData;
	if ( psRec->sCharacterData.iClass != s_ePendingFemaleClass )
		return;

	if ( !STRINGCOMPAREI( psRec->sCharacterData.szName, s_szPendingFemaleChar ) )
		return;

	STRINGCOPY( psRec->sCharacterData.Player.szBodyModel, s_szPendingFemaleBody );
	STRINGCOPY( psRec->sCharacterData.Player.szHeadModel, s_szPendingFemaleHead );
	CharacterGame::ChecksumUpdate( &psRec->sCharacterData );

	char szSaveLog[192] = { 0 };
	STRINGFORMAT( szSaveLog, "SAVE_CHUNK0_FEMALE char='%s' body='%s' head='%s'",
		psRec->sCharacterData.szName, psRec->sCharacterData.Player.szBodyModel, psRec->sCharacterData.Player.szHeadModel );
	WriteAnimDebugLine( szSaveLog );
}

static bool ApplyWorldPlayerModelPair( const char * pszBodyModel, const char * pszHeadModel )
{
	if ( !UNITDATA || UNITDATA->bNoMove || !pszBodyModel || pszBodyModel[0] == '\0' || !pszHeadModel || pszHeadModel[0] == '\0' )
		return false;
	if ( !ModelFileExists( pszBodyModel ) || !ModelFileExists( pszHeadModel ) )
		return false;

	ECharacterClass eSavedClass = UNITDATA->sCharacterData.iClass;
	char szBodyCopy[64] = { 0 };
	char szHeadCopy[64] = { 0 };
	CCharacterScreen::ResolveModelPathForClass( (int)eSavedClass, pszBodyModel, szBodyCopy, sizeof( szBodyCopy ) );
	STRINGCOPY( szHeadCopy, pszHeadModel );

	STRINGCOPY( UNITDATA->sCharacterData.Player.szBodyModel, szBodyCopy );
	STRINGCOPY( UNITDATA->sCharacterData.Player.szHeadModel, szHeadCopy );

	s_bSwappingModel = true;
	UNITDATA->bNoMove = TRUE;
	SETPLAYERPATTERN( UNITDATA, UNITDATA->sCharacterData.Player.szBodyModel, UNITDATA->sCharacterData.Player.szHeadModel );
	s_bSwappingModel = false;

	UNITDATA->bNoMove = FALSE;
	UNITDATA->sCharacterData.iClass = eSavedClass;
	UNITDATA->bVisible = TRUE;
	UNITDATA->bActive = (UNITDATA->pcBody != NULL) ? TRUE : FALSE;
	EnsureCrossGenderAnimations( UNITDATA );
	UPDATE_CHARACTER_CHECKSUM;
	UploadTexturesNow();

	return (UNITDATA->pcBody != NULL && UNITDATA->pcHead != NULL && UNITDATA->pcHeadMeshContainer != NULL);
}

void CCharacterScreen::ApplyPendingFemaleModelToWorldPlayer()
{
	// Do NOT touch UNITDATA, UpdateObjectID, CHECK_CHARACTER_CHECKSUM, or SAVE on frame 1 of world entry.
	// Record entry timestamp so EnforcePlayerModelConsistency() waits until world/NPCs/chat/stats fully load.
	s_dwWorldEnteredTick = TICKCOUNT;
	s_dwLastWorldCheckTick = 0;
	s_dwHeadlessSinceTick = 0;
	s_szLastCheckedWorldChar[0] = '\0';
	s_iWorldRepairAttempts = 0;
	s_iPendingStableChecks = 0;
}

void CCharacterScreen::EnforcePlayerModelConsistency()
{
	if ( !UNITDATA || UNITDATA->sCharacterData.iFlag <= 0 )
		return;

	DWORD dwNow = TICKCOUNT;
	if ( s_dwWorldEnteredTick == 0 )
	{
		s_dwWorldEnteredTick = dwNow;
		return;
	}

	if ( !STRINGCOMPAREI( s_szLastCheckedWorldChar, UNITDATA->sCharacterData.szName ) )
	{
		STRINGCOPY( s_szLastCheckedWorldChar, UNITDATA->sCharacterData.szName );
		s_dwWorldEnteredTick = dwNow;
		s_iWorldRepairAttempts = 0;
		s_dwHeadlessSinceTick = 0;
		s_iPendingStableChecks = 0;
		return;
	}

	// Wait for Game Server login, welcome chat, NPCs/bots, and initial model loading to finish cleanly
	if ( (dwNow - s_dwWorldEnteredTick) < 3500 )
		return;

	if ( s_dwLastWorldCheckTick != 0 && (dwNow - s_dwLastWorldCheckTick) < 800 )
		return;
	s_dwLastWorldCheckTick = dwNow;

	if ( UNITDATA->bNoMove || s_iWorldRepairAttempts >= 2 )
		return;

	// 1. Newly created character: always force SETPLAYERPATTERN once on world entry so Game.exe reloads the female mesh
	if ( s_szPendingFemaleChar[0] != '\0' &&
		UNITDATA->sCharacterData.iClass == s_ePendingFemaleClass &&
		STRINGCOMPAREI( UNITDATA->sCharacterData.szName, s_szPendingFemaleChar ) )
	{
		bool bPathMismatch = !STRINGCOMPAREI( UNITDATA->sCharacterData.Player.szBodyModel, s_szPendingFemaleBody ) ||
			!STRINGCOMPAREI( UNITDATA->sCharacterData.Player.szHeadModel, s_szPendingFemaleHead );
		bool bMeshMissing = (UNITDATA->pcBody == NULL || UNITDATA->pcHead == NULL || UNITDATA->pcHeadMeshContainer == NULL || (UNITDATA->iPatDispMode & 2) == 0);

		if ( s_iWorldRepairAttempts > 0 && !bPathMismatch && !bMeshMissing )
		{
			s_szPendingFemaleChar[0] = '\0';
			s_ePendingFemaleClass = CHARACTERCLASS_None;
			s_szPendingFemaleBody[0] = '\0';
			s_szPendingFemaleHead[0] = '\0';
			s_iPendingStableChecks = 0;
			return;
		}

		s_iPendingStableChecks = 0;
		s_iWorldRepairAttempts++;
		ApplyWorldPlayerModelPair( s_szPendingFemaleBody, s_szPendingFemaleHead );
		return;
	}

	// 2. Self-heal mismatched body/head or headless state on male classes (survives relogs and broken saves)
	if ( !UnitData::IsMaleCharacterClass( (int)UNITDATA->sCharacterData.iClass ) )
		return;

	bool bBodyFem = UnitData::IsFemaleBodyModelPath( UNITDATA->sCharacterData.Player.szBodyModel );
	bool bHeadFem = UnitData::IsFemaleHeadModelPath( UNITDATA->sCharacterData.Player.szHeadModel );
	bool bHeadMissing = (UNITDATA->sCharacterData.Player.szHeadModel[0] == '\0' ||
		UNITDATA->pcHead == NULL ||
		UNITDATA->pcHead->psModelData == NULL ||
		UNITDATA->pcHeadMeshContainer == NULL ||
		(UNITDATA->iPatDispMode & 2) == 0);

	if ( bBodyFem != bHeadFem )
	{
		const char * pszStarterBody = NULL;
		const char * pszDefaultBody = NULL;
		const char * pszHeadFmt = NULL;
		int iFemClass = 0;
		const char * pszLabel = NULL;
		if ( UnitData::GetFemaleBaseForMaleClass( (int)UNITDATA->sCharacterData.iClass, pszStarterBody, pszDefaultBody, pszHeadFmt, iFemClass, pszLabel ) )
		{
			char szFixBody[64] = { 0 };
			char szFixHead[64] = { 0 };
			if ( bBodyFem && ModelFileExists( UNITDATA->sCharacterData.Player.szBodyModel ) )
				STRINGCOPY( szFixBody, UNITDATA->sCharacterData.Player.szBodyModel );
			else
				BuildStarterBodyPath( pszStarterBody, pszDefaultBody, szFixBody, sizeof( szFixBody ) );

			if ( bHeadFem && ModelFileExists( UNITDATA->sCharacterData.Player.szHeadModel ) )
				STRINGCOPY( szFixHead, UNITDATA->sCharacterData.Player.szHeadModel );
			else
				BuildHeadPathWithFace( pszHeadFmt, 1, szFixHead, sizeof( szFixHead ) );

			if ( szFixBody[0] != '\0' && szFixHead[0] != '\0' )
			{
				s_dwHeadlessSinceTick = 0;
				s_iWorldRepairAttempts++;
				ApplyWorldPlayerModelPair( szFixBody, szFixHead );
			}
		}
		return;
	}

	if ( bBodyFem && bHeadFem && UNITDATA->sCharacterData.iClass == CHARACTERCLASS_Pikeman && !UNITDATA->bNoMove )
	{
		char szResolvedBody[64] = { 0 };
		CCharacterScreen::ResolveModelPathForClass( (int)UNITDATA->sCharacterData.iClass, UNITDATA->sCharacterData.Player.szBodyModel, szResolvedBody, sizeof( szResolvedBody ) );
		if ( szResolvedBody[0] != '\0' && !STRINGCOMPAREI( szResolvedBody, UNITDATA->sCharacterData.Player.szBodyModel ) )
		{
			s_iWorldRepairAttempts++;
			ApplyWorldPlayerModelPair( szResolvedBody, UNITDATA->sCharacterData.Player.szHeadModel );
			return;
		}
	}

	if ( !bHeadMissing || UNITDATA->bNoMove )
	{
		s_dwHeadlessSinceTick = 0;
		return;
	}

	if ( s_dwHeadlessSinceTick == 0 )
	{
		s_dwHeadlessSinceTick = dwNow;
		return;
	}

	if ( (dwNow - s_dwHeadlessSinceTick) < 1500 )
		return;

	s_dwHeadlessSinceTick = dwNow;
	s_iWorldRepairAttempts++;

	if ( bBodyFem )
	{
		const char * pszStarterBody = NULL;
		const char * pszDefaultBody = NULL;
		const char * pszHeadFmt = NULL;
		int iFemClass = 0;
		const char * pszLabel = NULL;
		if ( UnitData::GetFemaleBaseForMaleClass( (int)UNITDATA->sCharacterData.iClass, pszStarterBody, pszDefaultBody, pszHeadFmt, iFemClass, pszLabel ) )
		{
			char szFixHead[64] = { 0 };
			if ( bHeadFem && ModelFileExists( UNITDATA->sCharacterData.Player.szHeadModel ) )
				STRINGCOPY( szFixHead, UNITDATA->sCharacterData.Player.szHeadModel );
			else
				BuildHeadPathWithFace( pszHeadFmt, 1, szFixHead, sizeof( szFixHead ) );

			if ( szFixHead[0] != '\0' )
				ApplyWorldPlayerModelPair( UNITDATA->sCharacterData.Player.szBodyModel, szFixHead );
		}
	}
	else
	{
		const char * pszMaleBody = NULL;
		const char * pszMaleHeadFmt = NULL;
		if ( UnitData::GetMaleStarterForClass( (int)UNITDATA->sCharacterData.iClass, pszMaleBody, pszMaleHeadFmt ) )
		{
			char szFixHead[64] = { 0 };
			if ( UNITDATA->sCharacterData.Player.szHeadModel[0] != '\0' && ModelFileExists( UNITDATA->sCharacterData.Player.szHeadModel ) )
				STRINGCOPY( szFixHead, UNITDATA->sCharacterData.Player.szHeadModel );
			else
				BuildHeadPathWithFace( pszMaleHeadFmt, 1, szFixHead, sizeof( szFixHead ) );

			const char * pszBody = (UNITDATA->sCharacterData.Player.szBodyModel[0] != '\0' && ModelFileExists( UNITDATA->sCharacterData.Player.szBodyModel ))
				? UNITDATA->sCharacterData.Player.szBodyModel
				: pszMaleBody;

			if ( pszBody && szFixHead[0] != '\0' )
				ApplyWorldPlayerModelPair( pszBody, szFixHead );
		}
	}
}


void CCharacterScreen::OnRecvUserInfo( PacketUserInfo * psPacket )
{
	if ( !psPacket )
		return;

	s_bHasServerCharList = true;
	s_iServerCharCount = (psPacket->CharCount >= 0 && psPacket->CharCount <= 6) ? psPacket->CharCount : 0;
	STRINGCOPY( s_szServerUserID, psPacket->szUserID );

	{
		char szRecvLog[192] = { 0 };
		STRINGFORMAT( szRecvLog, "OnRecvUserInfo user='%s' count=%d", s_szServerUserID, s_iServerCharCount );
		WriteDeleteDebugLog( szRecvLog );
	}

	for ( int i = 0; i < 6; ++i )
	{
		if ( i < s_iServerCharCount )
			STRINGCOPY( s_szServerCharNames[i], psPacket->sCharacterData[i].szName );
		else
			s_szServerCharNames[i][0] = '\0';
	}

	// Clear deleted-name guard for any character confirmed removed by server
	for ( size_t d = 0; d < s_vDeletedNames.size(); )
	{
		bool bStillInServerList = false;
		for ( int i = 0; i < s_iServerCharCount; ++i )
		{
			if ( STRINGCOMPAREI( s_vDeletedNames[d].c_str(), s_szServerCharNames[i] ) )
			{
				bStillInServerList = true;
				break;
			}
		}
		if ( !bStillInServerList )
			s_vDeletedNames.erase( s_vDeletedNames.begin() + d );
		else
			++d;
	}
}

const char * CCharacterScreen::ResolveModelPathForClass( int iClass, const char * pszBodyModel, char * pszOut, size_t uOutSize )
{
	if ( !pszOut || uOutSize == 0 )
		return pszBodyModel;

	pszOut[0] = '\0';
	if ( !pszBodyModel || pszBodyModel[0] == '\0' )
		return pszOut;

	STRINGCOPYLEN( pszOut, (int)uOutSize, pszBodyModel );

	if ( iClass == CHARACTERCLASS_Pikeman )
	{
		if ( STRINGCOMPAREI( pszOut, "char\\tmABCD\\Ce001.ini" ) && ModelFileExists( "char\\tmABCD\\Ce001_m4f.ini" ) )
			STRINGCOPYLEN( pszOut, (int)uOutSize, "char\\tmABCD\\Ce001_m4f.ini" );
		else if ( STRINGCOMPAREI( pszOut, "char\\tmABCD\\E001.ini" ) && ModelFileExists( "char\\tmABCD\\E001_m4f.ini" ) )
			STRINGCOPYLEN( pszOut, (int)uOutSize, "char\\tmABCD\\E001_m4f.ini" );
	}

	return pszOut;
}

void CCharacterScreen::EnsureCrossGenderAnimationsForUnit( UnitData * pcUnit )
{
	EnsureCrossGenderAnimations( pcUnit );
}
