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
		int iW = 300;
		int iH = 44;
		int iX = (RESOLUTION_WIDTH >> 1) - (iW >> 1);
		int iY = 92;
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

		int iCandH = GetUnitRectHeight( pcCandidate );
		int iCurH = GetUnitRectHeight( pcCurrent );
		if ( iCandH != iCurH )
			return iCandH > iCurH;

		int iCandZ = pcCandidate->sRenderPoint.iZ;
		int iCurZ = pcCurrent->sRenderPoint.iZ;
		if ( iCandZ > 0 && iCurZ > 0 && iCandZ != iCurZ )
			return iCandZ < iCurZ;

		return false;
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

	void PatchModelAnimationsForMaleClass( ModelData * psModel, DWORD dwClassBit )
	{
		if ( !psModel || dwClassBit == 0 )
			return;

		int iCount = psModel->iNumModelAnimation;
		if ( iCount <= 0 || iCount > 512 )
			return;

		bool bAlreadyHasUniversal = false;
		for ( int i = 0; i < iCount; ++i )
		{
			const ModelAnimation & sAnim = psModel->saModelAnimation[i];
			if ( sAnim.iType == ANIMATIONTYPE_None || sAnim.iEndFrame <= sAnim.iBeginFrame )
				continue;
			if ( (DWORD)sAnim.eClassFlag == dwClassBit && sAnim.iItemIndexCount == 0 )
			{
				bAlreadyHasUniversal = true;
				break;
			}
		}

		// Allow original animations with matching type/weapon to accept this male class bit too
		for ( int i = 0; i < iCount; ++i )
		{
			ModelAnimation & sAnim = psModel->saModelAnimation[i];
			if ( sAnim.iType == ANIMATIONTYPE_None || sAnim.iEndFrame <= sAnim.iBeginFrame )
				continue;
			if ( sAnim.eClassFlag != 0 && ((DWORD)sAnim.eClassFlag & dwClassBit) == 0 )
				sAnim.eClassFlag = (EAnimationClassFlag)((DWORD)sAnim.eClassFlag | dwClassBit);
		}

		if ( bAlreadyHasUniversal )
			return;

		// Clone universal (iItemIndexCount = 0) entries scoped ONLY to dwClassBit so:
		//   - Real female classes (different class bit) are 100% unaffected.
		//   - Male classes using a female body animate cleanly unarmed AND with any weapon (Scythe, Spear, Sword, Staff, etc.).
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

		const int iOrigCount = iCount;
		for ( int t = 0; t < _countof( saEssentialTypes ); ++t )
		{
			EAnimationType eType = saEssentialTypes[t];
			// Collect one best source animation per distinct eMapTypeFlag (0=All, 1=Town, 2=BattleField)
			bool bSeenMapFlag[3] = { false, false, false };
			for ( int pass = 0; pass < 3; ++pass )
			{
				// pass 0 prefers armed/weapon-holding base animations (iItemIndexCount > 0, no skill override)
				// pass 1 accepts any armed animation, pass 2 falls back to unarmed/universal entries
				for ( int i = 0; i < iOrigCount; ++i )
				{
					const ModelAnimation & sSrc = psModel->saModelAnimation[i];
					if ( sSrc.iType != eType || sSrc.iEndFrame <= sSrc.iBeginFrame )
						continue;
					if ( pass == 0 && (sSrc.iItemIndexCount <= 0 || (eType != ANIMATIONTYPE_Skill && sSrc.uaSkill[0] != 0)) )
						continue;
					if ( pass == 1 && sSrc.iItemIndexCount <= 0 )
						continue;
					unsigned int uMap = (unsigned int)sSrc.eMapTypeFlag;
					if ( uMap > 2 )
						uMap = 0;
					if ( bSeenMapFlag[uMap] )
						continue;
					bSeenMapFlag[uMap] = true;

					if ( psModel->iNumModelAnimation < 512 )
					{
						ModelAnimation & sDst = psModel->saModelAnimation[psModel->iNumModelAnimation++];
						sDst = sSrc;
						sDst.eClassFlag = (EAnimationClassFlag)dwClassBit;
						sDst.iItemIndexCount = 0;
					}
				}
			}

			// Also add a MAPTYPEFLAG_None fallback if only town or field existed (preferring armed base stance)
			if ( !bSeenMapFlag[0] && (bSeenMapFlag[1] || bSeenMapFlag[2]) && psModel->iNumModelAnimation < 512 )
			{
				int iBestIdx = -1;
				for ( int i = 0; i < iOrigCount; ++i )
				{
					const ModelAnimation & sSrc = psModel->saModelAnimation[i];
					if ( sSrc.iType != eType || sSrc.iEndFrame <= sSrc.iBeginFrame )
						continue;
					if ( sSrc.iItemIndexCount > 0 && (eType == ANIMATIONTYPE_Skill || sSrc.uaSkill[0] == 0) )
					{
						iBestIdx = i;
						break;
					}
					if ( iBestIdx < 0 )
						iBestIdx = i;
				}
				if ( iBestIdx >= 0 )
				{
					ModelAnimation & sDst = psModel->saModelAnimation[psModel->iNumModelAnimation++];
					sDst = psModel->saModelAnimation[iBestIdx];
					sDst.eClassFlag = (EAnimationClassFlag)dwClassBit;
					sDst.iItemIndexCount = 0;
					sDst.eMapTypeFlag = ModelAnimation::MAPTYPEFLAG_None;
				}
			}
		}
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
			PatchModelAnimationsForMaleClass( psBodyA, dwClassBit );
		if ( psBodyB && psBodyB != psBodyA )
			PatchModelAnimationsForMaleClass( psBodyB, dwClassBit );

		if ( psBodyA && (pcUnit->psModelAnimation == NULL || pcUnit->GetAnimation() == ANIMATIONTYPE_None || pcUnit->iEndFrame <= pcUnit->iStartFrame) )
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
	}

	bool SafeApplyUnitPattern( UnitData * pcUnit, const char * pszBodyModel, const char * pszHeadModel )
	{
		if ( !pcUnit || !pszBodyModel || pszBodyModel[0] == '\0' || !pszHeadModel || pszHeadModel[0] == '\0' )
			return false;

		if ( !ModelFileExists( pszBodyModel ) || !ModelFileExists( pszHeadModel ) )
			return false;

		ECharacterClass eSavedClass = pcUnit->sCharacterData.iClass;
		char szResolvedBody[64] = { 0 };
		STRINGCOPY( szResolvedBody, pszBodyModel );
		if ( eSavedClass == CHARACTERCLASS_Pikeman )
		{
			if ( STRINGCOMPAREI( szResolvedBody, "char\\tmABCD\\Ce001.ini" ) && ModelFileExists( "char\\tmABCD\\Ce001_m4f.ini" ) )
				STRINGCOPY( szResolvedBody, "char\\tmABCD\\Ce001_m4f.ini" );
			else if ( STRINGCOMPAREI( szResolvedBody, "char\\tmABCD\\E001.ini" ) && ModelFileExists( "char\\tmABCD\\E001_m4f.ini" ) )
				STRINGCOPY( szResolvedBody, "char\\tmABCD\\E001_m4f.ini" );
		}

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
			// Only reset toggle once genuinely back on Character Select (avoid wiping during Select Class -> Select Face transition)
			if ( iNamedVisibleCount > 0 && s_dwLastUnnamedRenderTick != 0 && (dwNow - s_dwLastUnnamedRenderTick) > 750 )
			{
				ClearActiveToggleState();
			}
			return;
		}

		s_dwLastUnnamedRenderTick = dwNow;

		// Pick the active creation character across both Select Class (1 active) and Select Face (giant + small + lineup)
		UnitData * pcChosen = NULL;
		if ( iUnnamedRenderedCount == 1 )
		{
			pcChosen = pcFrontUnnamed;
		}
		else if ( s_eActiveMaleClass != CHARACTERCLASS_None && iActiveClassRenderedCount > 0 && pcActiveClassBest != NULL )
		{
			int iFrontH = GetUnitRectHeight( pcFrontUnnamed );
			int iActiveH = GetUnitRectHeight( pcActiveClassBest );
			bool bSwitchedToDifferentZoomedClass = (pcFrontUnnamed != NULL) &&
				(pcFrontUnnamed->sCharacterData.iClass != s_eActiveMaleClass) &&
				(iFrontH > 80) &&
				(iFrontH > ((iActiveH * 135) / 100));

			pcChosen = bSwitchedToDifferentZoomedClass ? pcFrontUnnamed : pcActiveClassBest;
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

			bool bRecentRender = (s_vTrackedUnits[i].dwLastRenderTick != 0) && ((dwNow - s_vTrackedUnits[i].dwLastRenderTick) <= 450);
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
		BuildHeadPathWithFace( pszHeadFmt, s_iDesiredFaceIndex, szTargetHead, sizeof( szTargetHead ) );

		if ( szTargetBody[0] == '\0' || szTargetHead[0] == '\0' )
		{
			s_bCreateFemale = false;
			s_bSwapBlocked = true;
			s_szActiveFemaleBody[0] = '\0';
			s_szActiveFemaleHead[0] = '\0';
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

			EAnimationType eCurAnim = pcTarget->GetAnimation();
			bool bIsMoving = (eCurAnim == ANIMATIONTYPE_Running || eCurAnim == ANIMATIONTYPE_Walking);
			if ( bIsMoving && !bForceSwap )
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
			bool bAllOk = true;
			for ( int i = 0; i < iTargetCount; ++i )
			{
				UnitData * pcTarget = apTracks[i]->pcUnit;
				if ( !pcTarget )
					continue;

				EAnimationType eCurAnim = pcTarget->GetAnimation();
				bool bIsMoving = (eCurAnim == ANIMATIONTYPE_Running || eCurAnim == ANIMATIONTYPE_Walking);
				if ( bIsMoving && !bForceSwap )
					continue;

				bool bTargetNeedsSwap = !STRINGCOMPAREI( pcTarget->sCharacterData.Player.szBodyModel, szTargetBody ) ||
					!STRINGCOMPAREI( pcTarget->sCharacterData.Player.szHeadModel, szTargetHead ) ||
					pcTarget->pcBody == NULL ||
					pcTarget->pcHead == NULL;

				if ( bTargetNeedsSwap && !SafeApplyUnitPattern( pcTarget, szTargetBody, szTargetHead ) )
				{
					bAllOk = false;
					break;
				}
			}

			if ( !bAllOk )
			{
				// Never leave a headless/broken preview character
				s_bCreateFemale = false;
				s_bSwapBlocked = true;
				s_szActiveFemaleBody[0] = '\0';
				s_szActiveFemaleHead[0] = '\0';
				RestoreMaleStarterForClass( s_eActiveMaleClass );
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
		for ( size_t i = 0; i < s_vTrackedUnits.size() && iCount < 12; ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( !pcUnit || !pcUnit->bVisible )
				continue;
			if ( !IsValidPrintableCharName( pcUnit->sCharacterData.szName ) )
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

	void SendDirectDeleteCharacter( const char * pszCharName )
	{
		if ( !pszCharName || pszCharName[0] == '\0' || !SOCKETL )
			return;

		PacketDeleteCharacter sPkt;
		ZeroMemory( &sPkt, sizeof( sPkt ) );
		sPkt.iLength = sizeof( PacketDeleteCharacter );
		sPkt.iHeader = PKTHDR_DeleteCharacter;
		if ( (char *)0x39033E8 )
			STRINGCOPY( sPkt.szUserID, (char *)0x39033E8 );
		STRINGCOPY( sPkt.szCharname, pszCharName );
		SENDPACKETL( &sPkt );

		// Hide deleted unit from local list immediately
		for ( size_t i = 0; i < s_vTrackedUnits.size(); ++i )
		{
			UnitData * pcUnit = s_vTrackedUnits[i].pcUnit;
			if ( pcUnit && STRINGCOMPAREI( pcUnit->sCharacterData.szName, pszCharName ) )
			{
				pcUnit->bVisible = FALSE;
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
		if ( iCount > 0 )
		{
			RECT rcTitle{ 18, 60, 228, 82 };
			FONTHANDLER->Draw( 0, rcTitle, "Borrar personaje (2 clics):", DT_LEFT | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 255, 190, 190 ) );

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

	DWORD dwBg = s_bCreateFemale
		? (bHover ? D3DCOLOR_ARGB( 228, 108, 36, 72 ) : D3DCOLOR_ARGB( 212, 84, 26, 56 ))
		: (bHover ? D3DCOLOR_ARGB( 228, 42, 48, 66 ) : D3DCOLOR_ARGB( 212, 24, 28, 38 ));
	DWORD dwBorder = s_bCreateFemale
		? (bHover ? D3DCOLOR_ARGB( 255, 255, 165, 210 ) : D3DCOLOR_ARGB( 255, 225, 120, 175 ))
		: (bHover ? D3DCOLOR_ARGB( 255, 235, 195, 110 ) : D3DCOLOR_ARGB( 255, 165, 140, 95 ));

	GRAPHICENGINE->DrawRectangle2D( rBox, dwBg );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX, rBox.iY, rBox.iWidth, 1 ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX, rBox.iY + rBox.iHeight - 1, rBox.iWidth, 1 ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX, rBox.iY, 1, rBox.iHeight ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( rBox.iX + rBox.iWidth - 1, rBox.iY, 1, rBox.iHeight ), dwBorder );

	const char * pszLine1 = s_bCreateFemale ? "Genero [Exp.]: FEMENINO (Activo)" : "Genero [Exp.]: Masculino";
	const char * pszLine2 = s_bCreateFemale
		? FormatString( "Base: %s - Click para volver a Masculino", s_szActiveFemaleLabel[0] ? s_szActiveFemaleLabel : "Femenina" )
		: FormatString( "Click para usar base femenina (%s)", s_szActiveFemaleLabel[0] ? s_szActiveFemaleLabel : "Femenina" );

	RECT rcTop{ rBox.iX, rBox.iY + 4, rBox.iX + rBox.iWidth, rBox.iY + 22 };
	RECT rcSub{ rBox.iX, rBox.iY + 22, rBox.iX + rBox.iWidth, rBox.iY + 40 };

	FONTHANDLER->Draw( 0, rcTop, pszLine1, DT_CENTER | DT_VCENTER | DT_SINGLELINE, s_bCreateFemale ? D3DCOLOR_ARGB( 255, 255, 215, 235 ) : D3DCOLOR_ARGB( 255, 245, 235, 200 ) );
	FONTHANDLER->Draw( 0, rcSub, pszLine2, DT_CENTER | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 205, 210, 220 ) );
}

EScreen CCharacterScreen::Frame()
{
	DWORD dwRet = CALLT( 0x00588710, GetThis() );
	CALLT( 0x00589500, GetThis() );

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

	if ( pcUnit == UNITDATA || pcUnit->sCharacterData.iType == CHARACTERTYPE_Player || pcUnit->PkMode_CharState == CHARACTERTYPE_Player )
		EnsureCrossGenderAnimations( pcUnit );

	if ( !GAMESCREEN || GAMESCREEN->GetActiveScreenType() != SCREEN_Character )
		return;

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
}

static bool ApplyWorldPlayerModelPair( const char * pszBodyModel, const char * pszHeadModel )
{
	if ( !UNITDATA || UNITDATA->bNoMove || !pszBodyModel || pszBodyModel[0] == '\0' || !pszHeadModel || pszHeadModel[0] == '\0' )
		return false;
	if ( !ModelFileExists( pszBodyModel ) || !ModelFileExists( pszHeadModel ) )
		return false;

	char szBodyCopy[64] = { 0 };
	char szHeadCopy[64] = { 0 };
	STRINGCOPY( szBodyCopy, pszBodyModel );
	STRINGCOPY( szHeadCopy, pszHeadModel );

	ECharacterClass eSavedClass = UNITDATA->sCharacterData.iClass;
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

	// 1. Newly created character: clear pending state if already loaded cleanly, or repair locally if mismatched
	if ( s_szPendingFemaleChar[0] != '\0' &&
		UNITDATA->sCharacterData.iClass == s_ePendingFemaleClass &&
		STRINGCOMPAREI( UNITDATA->sCharacterData.szName, s_szPendingFemaleChar ) )
	{
		bool bPathMismatch = !STRINGCOMPAREI( UNITDATA->sCharacterData.Player.szBodyModel, s_szPendingFemaleBody ) ||
			!STRINGCOMPAREI( UNITDATA->sCharacterData.Player.szHeadModel, s_szPendingFemaleHead );
		bool bMeshMissing = (UNITDATA->pcBody == NULL || UNITDATA->pcHead == NULL || UNITDATA->pcHeadMeshContainer == NULL || (UNITDATA->iPatDispMode & 2) == 0);

		if ( !bPathMismatch && !bMeshMissing )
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
