#include "stdafx.h"
#include "CLoginScreen.h"

UI::Image * p = nullptr;
const std::string CLoginScreen::loginVideoAnimationPath = "game\\textures\\misc\\login.asf";
const std::string CLoginScreen::backgroundSelectorImagePath = "game\\images\\login\\bg_selector.png";
const std::string CLoginScreen::backgroundServersSelectorImagePath = "game\\images\\login\\bg_servers.png";

namespace
{
	static bool s_bSoloAutoActive = false;
	static bool s_bSoloAutoDone = false;
	static std::string s_strSoloAccount;
	static std::string s_strSoloPasswordHash;
	static int s_iSoloServerIndex = 0;

	static DWORD s_dwLoginScreenInitTick = 0;
	static DWORD s_dwLastLoginSubmitTick = 0;
	static int s_iLoginSubmitAttempts = 0;

	static DWORD s_dwServerSelectEnterTick = 0;
	static DWORD s_dwLastServerSelectTick = 0;
	static int s_iServerSelectStep = 0;

	static bool s_bPendingMouseUp = false;
	static bool s_bPendingUsedSendInput = false;
	static int s_iPendingMouseX = 0;
	static int s_iPendingMouseY = 0;
	static int s_iPendingScreenX = 0;
	static int s_iPendingScreenY = 0;

	static bool s_bPendingRestoreCursor = false;
	static POINT s_ptSavedCursor = { 0, 0 };

	static bool s_bPendingKeyUp = false;
	static bool s_bPendingKeyUsedSendInput = false;

	static int s_iPrevLoggedState = -1;
	static bool s_bAutoLogTruncated = false;

	void WriteAutoLoginLog( const char * pszLine )
	{
		if ( !pszLine || pszLine[0] == '\0' )
			return;
		FILE * pLog = NULL;
		const char * pszMode = s_bAutoLogTruncated ? "a" : "w";
		if ( fopen_s( &pLog, "autologin_debug.log", pszMode ) == 0 && pLog )
		{
			s_bAutoLogTruncated = true;
			fprintf( pLog, "[%lu] %s\n", (unsigned long)GetTickCount(), pszLine );
			fclose( pLog );
		}
	}

	typedef LRESULT( CALLBACK * t_WndProcPT )(HWND, UINT, WPARAM, LPARAM);

	void SetExeMousePos( int iX, int iY )
	{
		*(WORD*)0x04B0B228 = (WORD)iX;
		*(WORD*)0x04B0B22A = (WORD)iY;
		*(int*)0x0A17518 = iX;
		*(int*)0x0A1751C = iY;
		*(int*)0x0A16194 = iX;
		*(int*)0x0A16198 = iY;
		if ( MOUSEHANDLER )
		{
			MOUSEHANDLER->GetPosition()->iX = iX;
			MOUSEHANDLER->GetPosition()->iY = iY;
		}
	}

	bool EnsureGameForeground( HWND hWnd )
	{
		if ( !hWnd )
			return false;

		HWND hWndEdt = *(HWND*)0x0A17544;
		HWND hFg = GetForegroundWindow();
		if ( hFg == hWnd || (hWndEdt && hFg == hWndEdt) )
			return true;

		if ( IsIconic( hWnd ) )
			ShowWindow( hWnd, SW_RESTORE );

		DWORD dwFgThread = hFg ? GetWindowThreadProcessId( hFg, NULL ) : 0;
		DWORD dwCurThread = GetCurrentThreadId();
		if ( dwFgThread && dwFgThread != dwCurThread )
			AttachThreadInput( dwCurThread, dwFgThread, TRUE );

		BringWindowToTop( hWnd );
		SetForegroundWindow( hWnd );
		SetFocus( hWnd );

		if ( dwFgThread && dwFgThread != dwCurThread )
			AttachThreadInput( dwCurThread, dwFgThread, FALSE );

		hFg = GetForegroundWindow();
		return (hFg == hWnd || (hWndEdt && hFg == hWndEdt));
	}

	bool MapVirtualToClientAndScreen( HWND hWnd, int iVirtualX, int iVirtualY, int & iOutClientX, int & iOutClientY, POINT & ptOutScreen )
	{
		iOutClientX = iVirtualX;
		iOutClientY = iVirtualY;
		ptOutScreen.x = 0;
		ptOutScreen.y = 0;

		if ( !hWnd )
			return false;

		int iW = (int)RESOLUTION_WIDTH;
		int iH = (int)RESOLUTION_HEIGHT;
		if ( iW <= 0 ) iW = 1024;
		if ( iH <= 0 ) iH = 768;

		RECT rcClient = { 0, 0, iW, iH };
		if ( GetClientRect( hWnd, &rcClient ) )
		{
			int iCliW = rcClient.right - rcClient.left;
			int iCliH = rcClient.bottom - rcClient.top;
			if ( iCliW > 0 && iCliH > 0 && (iCliW != iW || iCliH != iH) )
			{
				iOutClientX = (iVirtualX * iCliW) / iW;
				iOutClientY = (iVirtualY * iCliH) / iH;
			}
		}

		ptOutScreen.x = iOutClientX;
		ptOutScreen.y = iOutClientY;
		if ( !ClientToScreen( hWnd, &ptOutScreen ) )
			return false;

		return true;
	}

	bool TriggerSoloMouseDown( HWND hWnd, t_WndProcPT fnWndProcPT, int iVirtualX, int iVirtualY, bool & bOutFg, bool & bOutOnWnd, UINT & uOutSent, int & iOutCliX, int & iOutCliY, POINT & ptOutScr )
	{
		bOutFg = EnsureGameForeground( hWnd );
		bOutOnWnd = false;
		uOutSent = 0;

		if ( !MapVirtualToClientAndScreen( hWnd, iVirtualX, iVirtualY, iOutCliX, iOutCliY, ptOutScr ) )
			return false;

		SetExeMousePos( iVirtualX, iVirtualY );

		HWND hPt = WindowFromPoint( ptOutScr );
		HWND hWndEdt = *(HWND*)0x0A17544;
		bOutOnWnd = (hPt == hWnd || (hWndEdt && hPt == hWndEdt) || (hPt && IsChild( hWnd, hPt )));

		if ( bOutFg && bOutOnWnd )
		{
			if ( !s_bPendingRestoreCursor )
				GetCursorPos( &s_ptSavedCursor );

			SetCursorPos( ptOutScr.x, ptOutScr.y );

			INPUT sIn = {};
			sIn.type = INPUT_MOUSE;
			sIn.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
			uOutSent = SendInput( 1, &sIn, sizeof( INPUT ) );

			if ( uOutSent == 1 )
			{
				*(BOOL*)0x00A17568 = TRUE;
				s_bPendingMouseUp = true;
				s_bPendingUsedSendInput = true;
				s_bPendingRestoreCursor = true;
				s_iPendingMouseX = iVirtualX;
				s_iPendingMouseY = iVirtualY;
				s_iPendingScreenX = ptOutScr.x;
				s_iPendingScreenY = ptOutScr.y;
				return true;
			}

			SetCursorPos( s_ptSavedCursor.x, s_ptSavedCursor.y );
		}

		// Fallback when another window sits on top or SendInput is blocked by UIPI
		LPARAM lPos = MAKELPARAM( iOutCliX, iOutCliY );
		PostMessageA( hWnd, WM_MOUSEMOVE, 0, lPos );
		*(BOOL*)0x00A17568 = TRUE;
		if ( fnWndProcPT )
		{
			fnWndProcPT( hWnd, WM_MOUSEMOVE, 0, lPos );
			fnWndProcPT( hWnd, WM_LBUTTONDOWN, MK_LBUTTON, lPos );
		}
		PostMessageA( hWnd, WM_LBUTTONDOWN, MK_LBUTTON, lPos );

		s_bPendingMouseUp = true;
		s_bPendingUsedSendInput = false;
		s_iPendingMouseX = iOutCliX;
		s_iPendingMouseY = iOutCliY;
		s_iPendingScreenX = ptOutScr.x;
		s_iPendingScreenY = ptOutScr.y;
		return false;
	}

	void ReleasePendingInput( HWND hWnd, t_WndProcPT fnWndProcPT )
	{
		if ( s_bPendingMouseUp )
		{
			if ( s_bPendingUsedSendInput )
			{
				SetCursorPos( s_iPendingScreenX, s_iPendingScreenY );
				INPUT sUp = {};
				sUp.type = INPUT_MOUSE;
				sUp.mi.dwFlags = MOUSEEVENTF_LEFTUP;
				SendInput( 1, &sUp, sizeof( INPUT ) );
			}
			else if ( hWnd )
			{
				LPARAM lPos = MAKELPARAM( s_iPendingMouseX, s_iPendingMouseY );
				if ( fnWndProcPT )
					fnWndProcPT( hWnd, WM_LBUTTONUP, 0, lPos );
				PostMessageA( hWnd, WM_LBUTTONUP, 0, lPos );
			}
			*(BOOL*)0x00A17568 = FALSE;
			s_bPendingMouseUp = false;
			s_bPendingUsedSendInput = false;
			return;
		}

		if ( s_bPendingRestoreCursor )
		{
			SetCursorPos( s_ptSavedCursor.x, s_ptSavedCursor.y );
			s_bPendingRestoreCursor = false;
		}

		if ( s_bPendingKeyUp )
		{
			if ( s_bPendingKeyUsedSendInput )
			{
				INPUT sKeyUp = {};
				sKeyUp.type = INPUT_KEYBOARD;
				sKeyUp.ki.wVk = VK_RETURN;
				sKeyUp.ki.dwFlags = KEYEVENTF_KEYUP;
				SendInput( 1, &sKeyUp, sizeof( INPUT ) );
			}
			else if ( hWnd )
			{
				HWND hWndEdt = *(HWND*)0x0A17544;
				if ( hWndEdt )
					PostMessageA( hWndEdt, WM_KEYUP, VK_RETURN, 0xC01C0001 );
				if ( fnWndProcPT )
					fnWndProcPT( hWnd, WM_KEYUP, VK_RETURN, 0xC01C0001 );
			}
			*(BYTE*)(0x00A16318 + VK_RETURN) = FALSE;
			s_bPendingKeyUp = false;
			s_bPendingKeyUsedSendInput = false;
		}
	}

	void TriggerSoloReturnKeyDown( HWND hWnd, t_WndProcPT fnWndProcPT )
	{
		bool bFg = EnsureGameForeground( hWnd );
		*(BYTE*)(0x00A16318 + VK_RETURN) = TRUE;

		if ( bFg )
		{
			INPUT sKeyDown = {};
			sKeyDown.type = INPUT_KEYBOARD;
			sKeyDown.ki.wVk = VK_RETURN;
			if ( SendInput( 1, &sKeyDown, sizeof( INPUT ) ) == 1 )
			{
				s_bPendingKeyUp = true;
				s_bPendingKeyUsedSendInput = true;
				return;
			}
		}

		HWND hWndEdt = *(HWND*)0x0A17544;
		if ( hWndEdt )
			PostMessageA( hWndEdt, WM_KEYDOWN, VK_RETURN, 0x001C0001 );
		if ( fnWndProcPT )
			fnWndProcPT( hWnd, WM_KEYDOWN, VK_RETURN, 0x001C0001 );
		s_bPendingKeyUp = true;
		s_bPendingKeyUsedSendInput = false;
	}
}

void CLoginScreen::InitSoloAutoLogin()
{
	s_bSoloAutoActive = false;
	s_bPendingMouseUp = false;
	s_bPendingUsedSendInput = false;
	s_bPendingRestoreCursor = false;
	s_bPendingKeyUp = false;
	s_bPendingKeyUsedSendInput = false;
	s_iPrevLoggedState = -1;

	if ( s_bSoloAutoDone )
		return;

	INI::CReader cReader( "game.ini" );
	bool bEnabled = (cReader.ReadInt( "AutoLogin", "Enabled", 0 ) != 0);
	bool bSkipLogin = (cReader.ReadInt( "AutoLogin", "SkipLogin", 1 ) != 0);
	std::string strMode = cReader.ReadString( "Network", "Mode" );
	std::string strAcc = cReader.ReadString( "AutoLogin", "Account" );
	std::string strHash = cReader.ReadString( "AutoLogin", "PasswordHash" );
	int iSrvIdx = cReader.ReadInt( "AutoLogin", "ServerIndex", 0 );

	if ( !bEnabled || !bSkipLogin || !STRINGCOMPAREI( strMode.c_str(), "offline" ) )
		return;

	if ( strAcc.empty() || strHash.length() != 64 )
		return;

	s_bSoloAutoActive = true;
	s_bAutoLogTruncated = false;
	s_strSoloAccount = strAcc;
	s_strSoloPasswordHash = strHash;
	s_iSoloServerIndex = (iSrvIdx >= 0 && iSrvIdx < 4) ? iSrvIdx : 0;

	s_dwLoginScreenInitTick = GetTickCount();
	s_dwLastLoginSubmitTick = 0;
	s_iLoginSubmitAttempts = 0;
	s_dwServerSelectEnterTick = 0;
	s_dwLastServerSelectTick = 0;
	s_iServerSelectStep = 0;

	STRINGCOPYLEN( (char*)0x039033E8, 32, s_strSoloAccount.c_str() );
	STRINGCOPYLEN( (char*)0x039032E8, 32, "********" );

	HWND hWndEdt = *(HWND*)0x0A17544;
	if ( hWndEdt )
		SetWindowTextA( hWndEdt, (char*)0x039033E8 );

	char szLog[192] = { 0 };
	STRINGFORMAT( szLog, "InitSoloAutoLogin acc='%s' srv=%d res=%dx%d",
		s_strSoloAccount.c_str(), s_iSoloServerIndex, (int)RESOLUTION_WIDTH, (int)RESOLUTION_HEIGHT );
	WriteAutoLoginLog( szLog );
}

bool CLoginScreen::IsSoloAutoLoginActive()
{
	return s_bSoloAutoActive && !s_bSoloAutoDone;
}

void CLoginScreen::MarkSoloAutoLoginDone()
{
	HWND hWnd = DX::Graphic::GetWindowHandler();
	t_WndProcPT fnWndProcPT = (t_WndProcPT)0x0041C330;
	if ( s_bPendingMouseUp || s_bPendingKeyUp || s_bPendingRestoreCursor )
	{
		ReleasePendingInput( hWnd, fnWndProcPT );
		if ( s_bPendingRestoreCursor )
		{
			SetCursorPos( s_ptSavedCursor.x, s_ptSavedCursor.y );
			s_bPendingRestoreCursor = false;
		}
		if ( s_bPendingKeyUp )
			ReleasePendingInput( hWnd, fnWndProcPT );
	}

	if ( s_bSoloAutoActive )
		WriteAutoLoginLog( "MarkSoloAutoLoginDone" );
	s_bSoloAutoDone = true;
	s_bSoloAutoActive = false;
}

void CLoginScreen::RenderSoloLoadingOverlay()
{
	if ( !IsSoloAutoLoginActive() )
		return;

	int iW = (int)RESOLUTION_WIDTH;
	int iH = (int)RESOLUTION_HEIGHT;
	if ( iW <= 0 ) iW = 1024;
	if ( iH <= 0 ) iH = 768;

	// Solid full-screen cover so Login box, ASF video, and Server Select never flash on screen
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( 0, 0, iW, iH ), D3DCOLOR_ARGB( 255, 10, 11, 15 ) );

	int iBoxW = 380;
	int iBoxH = 78;
	int iBoxX = (iW - iBoxW) >> 1;
	int iBoxY = (iH - iBoxH) >> 1;
	DWORD dwBorder = D3DCOLOR_ARGB( 255, 175, 140, 78 );

	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( iBoxX, iBoxY, iBoxW, iBoxH ), D3DCOLOR_ARGB( 255, 20, 22, 30 ) );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( iBoxX, iBoxY, iBoxW, 1 ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( iBoxX, iBoxY + iBoxH - 1, iBoxW, 1 ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( iBoxX, iBoxY, 1, iBoxH ), dwBorder );
	GRAPHICENGINE->DrawRectangle2D( Rectangle2D( iBoxX + iBoxW - 1, iBoxY, 1, iBoxH ), dwBorder );

	RECT rcTitle{ iBoxX, iBoxY + 12, iBoxX + iBoxW, iBoxY + 38 };
	RECT rcSub{ iBoxX, iBoxY + 40, iBoxX + iBoxW, iBoxY + 64 };

	const char * pszTitle = FormatString( "Entering Solo World (%s)...", s_strSoloAccount.c_str() );
	const char * pszSub = "Connecting directly to Character Select...";
	FONTHANDLER->Draw( 0, rcTitle, pszTitle, DT_CENTER | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 244, 228, 188 ) );
	FONTHANDLER->Draw( 0, rcSub, pszSub, DT_CENTER | DT_VCENTER | DT_SINGLELINE, D3DCOLOR_ARGB( 255, 175, 180, 192 ) );
}

const std::string & CLoginScreen::GetSoloAutoLoginAccount()
{
	return s_strSoloAccount;
}

const std::string & CLoginScreen::GetSoloAutoLoginPasswordHash()
{
	return s_strSoloPasswordHash;
}

CLoginScreen::CLoginScreen()
{
	CALLT((DWORD)ELoginScreenFunction::LOGIN_SCREEN_CONSTRUCTOR, GetThis());
	loginScreenSelector = std::make_shared<UI::Window>(Rectangle2D((RESOLUTION_WIDTH >> 2) - 120, RESOLUTION_HEIGHT - 120, 200, 75));
	loginScreenSelector->SetImage(UI::ImageLoader::LoadImage(this->backgroundSelectorImagePath.c_str()));

	this->serverSelector = std::make_shared<UI::Window>(Rectangle2D((RESOLUTION_WIDTH / 2) - (395 / 2), (RESOLUTION_HEIGHT / 2), 395, 71));
	this->serverSelector2 = std::make_shared<UI::Window>(Rectangle2D((RESOLUTION_WIDTH / 2)- (395 / 2), (RESOLUTION_HEIGHT / 2), 395, 71));
	//this->serverSelector2->SetImage(UI::ImageLoader::LoadImage(this->backgroundServersSelectorImagePath.c_str()));

	// Seasonal Info Text
	pWindowSeasonalInfo = std::make_shared<UI::Window>(Rectangle2D((RESOLUTION_WIDTH/2)-(570/2), (RESOLUTION_HEIGHT/2), 570, 84));
	pWindowSeasonalInfo->SetImage(UI::ImageLoader::LoadImage("game\\images\\login\\seasonal_overlay.png"));
}

CLoginScreen::~CLoginScreen()
{
	CALLT((DWORD)ELoginScreenFunction::LOGIN_SCREEN_DECONSTRUCTOR, GetThis());
	loginScreenSelector.reset();
	this->serverSelector.reset();
	this->serverSelector2.reset();
}

BOOL CLoginScreen::Init()
{
	CALLT( 0x0059E570, GetThis() );
	CALL( 0x0066D060 );

	InitSoloAutoLogin();

	EXETexture::GetInstance()->ReadTextures();

	if ( RESOLUTION_WIDTH < 1024 && RESOLUTION_HEIGHT < 768 )
	{
		this->setCompatibleResolution();
	}

	INI::CReader cReader( "game.ini" );
	BOOL bImageBasedLogin = cReader.ReadBool( "Login", "ImageBasedLogin" );

	int iCurrentSelectedWorld = cReader.ReadInt( "Login", "SelectedServerNum" );

	#if defined (SKILLS_TESTING_TEMP) //skills testing 2.0
	{
		iCurrentSelectedWorld = WORLDID_Seasonal;
	}
	#elif defined (DEV_MODE) //dev mode
	{
		iCurrentSelectedWorld = WORLDID_Dev;
	}

	#elif defined (SEASONAL_IS_ACTIVE) //seasonal is active!
	{
		iCurrentSelectedWorld = WORLDID_Seasonal;
	}
	#else //normal - there is only 'Babel'
	{
		iCurrentSelectedWorld = WORLDID_Babel;
	}
	#endif


	this->currentSelectedWorld = iCurrentSelectedWorld;

	BOOL isImageBasedLogin = cReader.ReadBool ( "Login", "ImageBasedLogin" );

	//Video Selector
	Rectangle2D uiPosition(10, 10, 13, 13);

	uiPosition.iY += 20;
	this->createCheckbox(uiPosition, checkboxData((int)CHECKBOX_ID::IS_IMAGE_BACKGROUND, isImageBasedLogin, "Image Only", this->loginScreenSelector));

	uiPosition.iY += 20;
	this->createCheckbox(uiPosition, checkboxData((int)CHECKBOX_ID::IS_VIDEO_BACKGROUND, !isImageBasedLogin, "Animated Login", this->loginScreenSelector));


#ifdef DEV_MODE
	// Server selector
	uiPosition.iY = 5;
	uiPosition.iX = 165;




	auto babelCheckBox =this->createCheckbox(uiPosition, checkboxData((int)CHECKBOX_ID::WORLD_ID_BABEL, FALSE, "Main", this->serverSelector2));

	uiPosition.iY += 20;

#if defined (SKILLS_TESTING_TEMP)
	babelCheckBox->SetEnabled ( FALSE );
	auto seasonalCheckBox = this->createCheckbox(uiPosition, checkboxData((int)CHECKBOX_ID::WORLD_ID_SEASONAL, FALSE, "Seasonal", this->serverSelector2));
#else
	auto seasonalCheckBox = this->createCheckbox(uiPosition, checkboxData((int)CHECKBOX_ID::WORLD_ID_SEASONAL, FALSE, "Seasonal", this->serverSelector2));
#ifndef SEAONSAL_IS_ACTIVE
	seasonalCheckBox->SetEnabled ( FALSE );
#endif // !SEAONSAL_IS_ACTIVE

#endif



	#ifdef DEV_MODE
	{
		uiPosition.iY += 20;
		this->createCheckbox( uiPosition, checkboxData( (int)CHECKBOX_ID::WORLD_ID_DEV, FALSE, "Developer", this->serverSelector2 ) );
	}
	#endif

	#if defined(SEASONAL_IS_ACTIVE) || defined (SKILLS_TESTING_TEMP)
	{
		this->serverSelector2->GetElement<UI::CheckBox>( (int)CHECKBOX_ID::WORLD_ID_SEASONAL )->SetCheck( TRUE );
	}
	#elif defined (DEV_MODE)
	{
		this->serverSelector2->GetElement<UI::CheckBox>( (int)CHECKBOX_ID::WORLD_ID_DEV )->SetCheck( TRUE );
	}
	#endif

#endif

	GAMEWORLD->SetWorld ( (EWorldID)this->currentSelectedWorld );
	GAMEWORLD->Apply ();

	if ( !IsSoloAutoLoginActive() )
	{
		this->currentSelectedLoginRender = isImageBasedLogin ? (int)CHECKBOX_ID::IS_VIDEO_BACKGROUND : (int)CHECKBOX_ID::IS_IMAGE_BACKGROUND;
		onCheckboxClick(isImageBasedLogin ? (int)CHECKBOX_ID::IS_IMAGE_BACKGROUND : (int)CHECKBOX_ID::IS_VIDEO_BACKGROUND, UIEventArgs{});
	}

	return TRUE;
}

void CLoginScreen::Shutdown()
{
	DXVIDEORENDERER->Shutdown();
}

void CLoginScreen::Render3D()
{
	if ( IsSoloAutoLoginActive() )
		return;

	LOGINHANDLER->RenderServerSelectBox (); //login box
	DXVIDEORENDERER->Render();
	CALLT ( 0x0059E7A0, GetThis () );
}

void CLoginScreen::Render2D()
{
	if ( IsSoloAutoLoginActive() )
	{
		// Allow native 2D layout state update without showing any visual frame
		CALLT( 0x0059D790, GetThis() );
		RenderSoloLoadingOverlay();
		return;
	}

	this->serverSelector->SetPosition((RESOLUTION_WIDTH/2) - 60, (RESOLUTION_HEIGHT/2) + 90);

	if ( GAMESCREEN->GetActiveScreenType () == SCREEN_Login )
	{
		// Position Seasonal Info Text
		pWindowSeasonalInfo->SetPosition((RESOLUTION_WIDTH/2) - (570/2), (RESOLUTION_HEIGHT/2) - 350);

		if ( ( (CLoginScreen *)GAMESCREEN->GetActiveScreen () )->GetCurrentState () != ELoginState::LOGINSTATE_ServerSelect )
		{
			this->serverSelector2->SetPosition ( ( RESOLUTION_WIDTH / 2 ) - ( 190 ), ( RESOLUTION_HEIGHT / 2 ) + 73 );
		}
		else
		{
			this->serverSelector2->SetPosition ( -100, -100 );
		}
	}

	loginScreenSelector->SetPosition ( ( RESOLUTION_WIDTH >> 2 ) - 120, RESOLUTION_HEIGHT - 120 );
	this->serverSelector->Render ( 0, 0, DX::Graphic::GetWidthBackBuffer (), DX::Graphic::GetHeightBackBuffer (), 0, 0 );

	if ( GAMESCREEN->GetActiveScreenType () == SCREEN_Login )
	{
		if ( ( (CLoginScreen *)GAMESCREEN->GetActiveScreen () )->GetCurrentState () != ELoginState::LOGINSTATE_ServerSelect )
		{
			this->serverSelector2->Render ( 0, 0, DX::Graphic::GetWidthBackBuffer (), DX::Graphic::GetHeightBackBuffer (), 0, 0 );

			// Render Seasonal Info Text
			// pWindowSeasonalInfo->Render ( 0, 0, DX::Graphic::GetWidthBackBuffer (), DX::Graphic::GetHeightBackBuffer (), 0, 0 );
		}
	}

	loginScreenSelector->Render ( 0, 0, DX::Graphic::GetWidthBackBuffer (), DX::Graphic::GetHeightBackBuffer (), 0, 0 );

	CALLT( 0x0059D790, GetThis() );
}

EScreen CLoginScreen::Frame()
{
	DWORD dwRet = CALLT( 0x0059D860, GetThis() );

	if ( !IsSoloAutoLoginActive() )
		DXVIDEORENDERER->Update();

	SOCKETGAME->PingConnections();

	if ( dwRet == 2 )
	{
		WriteAutoLoginLog( "LoginScreen -> SCREEN_Character (dwRet==2)" );
		MarkSoloAutoLoginDone();
		return SCREEN_Character;
	}

	updateSoloAutoLogin();

	return SCREEN_Login;
}

void CLoginScreen::updateSoloAutoLogin()
{
	t_WndProcPT fnWndProcPT = (t_WndProcPT)0x0041C330;
	HWND hWnd = DX::Graphic::GetWindowHandler();
	if ( !hWnd )
		return;

	if ( s_bPendingMouseUp || s_bPendingRestoreCursor || s_bPendingKeyUp )
	{
		ReleasePendingInput( hWnd, fnWndProcPT );
		return;
	}

	if ( !IsSoloAutoLoginActive() )
		return;

	DWORD dwNow = GetTickCount();
	ELoginState eState = GetCurrentState();
	DWORD dwElapsedInit = dwNow - s_dwLoginScreenInitTick;

	if ( (int)eState != s_iPrevLoggedState )
	{
		char szSt[128] = { 0 };
		STRINGFORMAT( szSt, "State %d -> %d (elapsed=%lu ms, box=%d,%d)",
			s_iPrevLoggedState, (int)eState, (unsigned long)dwElapsedInit,
			sLoginBoxPosition.iX, sLoginBoxPosition.iY );
		WriteAutoLoginLog( szSt );

		if ( eState == ELoginState::LOGINSTATE_Opening )
		{
			s_dwLastLoginSubmitTick = 0; // Click LOGIN immediately on first Opening frame
		}
		else if ( eState == ELoginState::LOGINSTATE_ServerSelect )
		{
			s_dwServerSelectEnterTick = dwNow;
			s_dwLastServerSelectTick = 0; // Click Server 0 immediately on first ServerSelect frame
			s_iServerSelectStep = 0;
		}
		s_iPrevLoggedState = (int)eState;
	}

	// Failsafe: if local server wasn't reachable within 6 seconds, reveal normal Login screen
	if ( dwElapsedInit >= 6000 )
	{
		WriteAutoLoginLog( "Timeout 6000ms reached - revealing normal Login screen" );
		MarkSoloAutoLoginDone();
		return;
	}

	if ( eState == ELoginState::LOGINSTATE_Opening || (eState == ELoginState::LOGINSTATE_None && dwElapsedInit >= 120) )
	{
		STRINGCOPYLEN( (char*)0x039033E8, 32, s_strSoloAccount.c_str() );
		STRINGCOPYLEN( (char*)0x039032E8, 32, "********" );

		if ( s_dwLastLoginSubmitTick != 0 && (dwNow - s_dwLastLoginSubmitTick) < 150 )
			return;

		if ( s_iLoginSubmitAttempts >= 25 )
			return; // Keep s_bSoloAutoActive TRUE so manual LOGIN click still uses PasswordHash

		s_dwLastLoginSubmitTick = dwNow;

		// Verified exact LOGIN button bounds from client 1024x768 & DXGraphicEngine::SetLoginBoxPosition:
		// Panel shifts with (W/2, H/2); button rect spans (+85..+173) x (+11..+50), center (+129, +30).
		if ( (s_iLoginSubmitAttempts % 4) != 3 )
		{
			static const int s_iaOffX[] = { 129, 130, 122, 138, 129 };
			static const int s_iaOffY[] = {  30,  26,  35,  22,  39 };
			int iIdx = s_iLoginSubmitAttempts % _countof( s_iaOffX );
			int iClickX = ((int)RESOLUTION_WIDTH >> 1) + s_iaOffX[iIdx];
			int iClickY = ((int)RESOLUTION_HEIGHT >> 1) + s_iaOffY[iIdx];

			bool bFg = false, bOnWnd = false;
			UINT uSent = 0;
			int iCliX = 0, iCliY = 0;
			POINT ptScr = { 0, 0 };
			TriggerSoloMouseDown( hWnd, fnWndProcPT, iClickX, iClickY, bFg, bOnWnd, uSent, iCliX, iCliY, ptScr );

			if ( s_iLoginSubmitAttempts < 5 )
			{
				char szClk[192] = { 0 };
				STRINGFORMAT( szClk, "Click LOGIN #%d virt=(%d,%d) cli=(%d,%d) scr=(%ld,%ld) fg=%d onWnd=%d sendIn=%u state=%d",
					s_iLoginSubmitAttempts, iClickX, iClickY, iCliX, iCliY,
					(long)ptScr.x, (long)ptScr.y, (int)bFg, (int)bOnWnd, uSent, (int)eState );
				WriteAutoLoginLog( szClk );
			}
		}
		else
		{
			TriggerSoloReturnKeyDown( hWnd, fnWndProcPT );
			if ( s_iLoginSubmitAttempts < 6 )
				WriteAutoLoginLog( "SendInput/Key VK_RETURN down (LOGIN fallback)" );
		}

		s_iLoginSubmitAttempts++;
	}
	else if ( eState == ELoginState::LOGINSTATE_Connecting )
	{
		s_dwServerSelectEnterTick = 0;
	}
	else if ( eState == ELoginState::LOGINSTATE_ServerSelect )
	{
		if ( s_dwServerSelectEnterTick == 0 )
			s_dwServerSelectEnterTick = dwNow;

		if ( s_dwLastServerSelectTick != 0 && (dwNow - s_dwLastServerSelectTick) < 120 )
			return;

		if ( s_iServerSelectStep >= 24 )
			return;

		s_dwLastServerSelectTick = dwNow;

		if ( (s_iServerSelectStep % 5) == 4 )
		{
			TriggerSoloReturnKeyDown( hWnd, fnWndProcPT );
		}
		else
		{
			// LoginModel.cpp: server select box at (W/2 - 115, H/2 + 43), size 230x161.
			// Server 0 row sits below the SELECT SERVER header around boxTopY + 42..68.
			static const int s_iaServerRowOffsets[] = { 54, 48, 60, 66, 42, 74, 82, 54 };
			int iBoxTopY = ((int)RESOLUTION_HEIGHT >> 1) + (161 / 3) - 10;
			int iCenterX = ((int)RESOLUTION_WIDTH >> 1);
			int iRowOffset = s_iaServerRowOffsets[s_iServerSelectStep % _countof( s_iaServerRowOffsets )] + (s_iSoloServerIndex * 18);
			if ( iRowOffset > 105 )
				iRowOffset = 105;
			int iClickY = iBoxTopY + iRowOffset;

			bool bFg = false, bOnWnd = false;
			UINT uSent = 0;
			int iCliX = 0, iCliY = 0;
			POINT ptScr = { 0, 0 };
			TriggerSoloMouseDown( hWnd, fnWndProcPT, iCenterX, iClickY, bFg, bOnWnd, uSent, iCliX, iCliY, ptScr );

			if ( s_iServerSelectStep < 4 )
			{
				char szSrv[192] = { 0 };
				STRINGFORMAT( szSrv, "Click Server #%d virt=(%d,%d) cli=(%d,%d) scr=(%ld,%ld) fg=%d onWnd=%d sendIn=%u",
					s_iServerSelectStep, iCenterX, iClickY, iCliX, iCliY,
					(long)ptScr.x, (long)ptScr.y, (int)bFg, (int)bOnWnd, uSent );
				WriteAutoLoginLog( szSrv );
			}
		}

		s_iServerSelectStep++;
	}
}

void CLoginScreen::OnMouseMove(CMouse * pcMouse)
{
	if ( IsSoloAutoLoginActive() )
		return;
	SETTINGSHANDLER->GetWindow()->OnMouseMove(pcMouse);
	loginScreenSelector->OnMouseMove(pcMouse, 0, 0, DX::Graphic::GetWidthBackBuffer(), DX::Graphic::GetHeightBackBuffer(), 0, 0);
	this->serverSelector2->OnMouseMove(pcMouse, 0, 0, DX::Graphic::GetWidthBackBuffer(), DX::Graphic::GetHeightBackBuffer(), 0, 0);
}

BOOL CLoginScreen::OnMouseClick(CMouse * pcMouse)
{
	if ( IsSoloAutoLoginActive() )
		return FALSE;

	if (loginScreenSelector->OnMouseClick(pcMouse, 0, 0, DX::Graphic::GetWidthBackBuffer(), DX::Graphic::GetHeightBackBuffer(), 0, 0))
		return TRUE;

	if (this->serverSelector2->OnMouseClick(pcMouse, 0, 0, DX::Graphic::GetWidthBackBuffer(), DX::Graphic::GetHeightBackBuffer(), 0, 0))
		return TRUE;

	if (pcMouse->GetEvent() == EMouseEvent::ClickDownL)
		bShowNotify = FALSE;

	return FALSE;
}

void CLoginScreen::OnUpdateResolution()
{
	if (!MESSAGEBOX->GetType())
	{
		return;
	}

	SETTINGSHANDLER->GetModel()->GetSettings().dwWidth = 1024;
	SETTINGSHANDLER->GetModel()->GetSettings().dwHeight = 768;
	SETTINGSHANDLER->GetModel()->WriteSettings();

	GRAPHICENGINE->ResolutionChange(FALSE, 1024, 768);
	GRAPHICENGINE->Reset(SETTINGSHANDLER->GetModel()->GetSettings().bWindowed, SETTINGSHANDLER->GetModel()->GetSettings().dwWidth, SETTINGSHANDLER->GetModel()->GetSettings().dwHeight, TRUE);

	DXGraphicEngine::ResizeWindow();
}

void CLoginScreen::onCheckboxClick(int checkboxID, UIEventArgs e)
{
	switch (checkboxID)
	{
		case (int)CHECKBOX_ID::IS_IMAGE_BACKGROUND:
			this->setImageModeBackground();
			break;
		case (int)CHECKBOX_ID::IS_VIDEO_BACKGROUND:
			this->setVideoModeBackground();
			break;
		case (int)CHECKBOX_ID::WORLD_ID_BABEL:
		case (int)CHECKBOX_ID::WORLD_ID_SEASONAL:
		case (int)CHECKBOX_ID::WORLD_ID_DEV:
			this->setCurrentWorld(checkboxID);
			break;
	}
}

void CLoginScreen::setVideoModeBackground()
{
  	if (!DXVIDEORENDERER->Init(this->loginVideoAnimationPath))
	{
		return;
	}

	DXVIDEORENDERER->SetFPS(60);
	DXVIDEORENDERER->Loop(TRUE);
	DXVIDEORENDERER->SetPosition(DXVIDEORENDERER->GetPosition());
	DXVIDEORENDERER->Run();

	this->isLoginVideo = TRUE;
	this->loginScreenSelector->GetElement<UI::CheckBox>((int)CHECKBOX_ID::IS_VIDEO_BACKGROUND)->SetCheck(TRUE);
	this->loginScreenSelector->GetElement<UI::CheckBox>(this->currentSelectedLoginRender)->SetCheck(FALSE);
	this->currentSelectedLoginRender = (int)CHECKBOX_ID::IS_VIDEO_BACKGROUND;

	INI::CReader cReader("game.ini");
	cReader.WriteBool("Login", "ImageBasedLogin", FALSE);
}

void CLoginScreen::setImageModeBackground()
{
	DXVIDEORENDERER->Shutdown();

	this->isLoginVideo = FALSE;
	this->loginScreenSelector->GetElement<UI::CheckBox>((int)CHECKBOX_ID::IS_IMAGE_BACKGROUND)->SetCheck(TRUE);
	this->loginScreenSelector->GetElement<UI::CheckBox>(this->currentSelectedLoginRender)->SetCheck(FALSE);
	this->currentSelectedLoginRender = (int)CHECKBOX_ID::IS_IMAGE_BACKGROUND;

	INI::CReader cReader("game.ini");
	cReader.WriteBool("Login", "ImageBasedLogin", TRUE);
}

void CLoginScreen::setCurrentWorld(int worldID)
{
	if (this->currentSelectedWorld == worldID)
	{
		this->serverSelector2->GetElement<UI::CheckBox>(worldID)->SetCheck(TRUE);
		return;
	}

	GAMEWORLD->SetWorld((EWorldID)worldID);
	GAMEWORLD->Apply();

	this->serverSelector2->GetElement<UI::CheckBox>(this->currentSelectedWorld)->SetCheck(FALSE);
	this->serverSelector2->GetElement<UI::CheckBox>(worldID)->SetCheck(TRUE);

	this->currentSelectedWorld = worldID;

	INI::CReader cReader("game.ini");


#if defined (SEASONAL_IS_ACTIVE)
	cReader.WriteInt("Login", FormatString("SelectedServerNumS%d",  CURRENT_SEASONAL_NUM ), worldID);
#else
	cReader.WriteInt("Login", "SelectedServerNum", worldID);
#endif


}

void CLoginScreen::setCompatibleResolution()
{
	MESSAGEBOX->SetBoxType(CMessageBox::BOXTYPEID_OkCancel);
	MESSAGEBOX->SetTitle("Warning");
	MESSAGEBOX->SetDescription("Deprecated resolution! We will update your resolution.");
	MESSAGEBOX->SetEvent(std::bind(&CLoginScreen::OnUpdateResolution, this));
	MESSAGEBOX->Show();
}

UI::CheckBox_ptr CLoginScreen::createCheckbox(const Rectangle2D& checkBoxRectangle, checkboxData& checkboxInformation)
{
	UI::CheckBox_ptr checkBox = std::make_shared<UI::CheckBox>(checkBoxRectangle);
	checkBox->SetFont("Arial", 16, 6, FALSE, FALSE, -1);
	checkBox->SetText(checkboxInformation.text);
	checkBox->SetID(checkboxInformation.id);
	checkBox->SetCheck(checkboxInformation.state);
	checkBox->SetEvent(UI::Event::Build(std::bind(&CLoginScreen::onCheckboxClick, this, checkboxInformation.id, std::placeholders::_1)));
	checkBox->SetImage(UI::ImageLoader::LoadImage("game\\images\\UI\\checkbox.png"), UI::ImageLoader::LoadImage("game\\images\\UI\\checkbox_.png"));
	checkboxInformation.windowSelector->AddElement(checkBox);

	return checkBox;
}
