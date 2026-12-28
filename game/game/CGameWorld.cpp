#include "stdafx.h"
#include "CGameWorld.h"
#include "CReader.h"


static bool ResolveHostIPv4( const std::string & strHost, ULONG & ulOutAddr )
{
	size_t start = strHost.find_first_not_of( " \t\r\n" );
	if ( start == std::string::npos )
		return false;
	size_t end = strHost.find_last_not_of( " \t\r\n" );
	std::string clean = strHost.substr( start, end - start + 1 );

	unsigned long ulAddr = inet_addr( clean.c_str() );
	if ( ulAddr != INADDR_NONE )
	{
		ulOutAddr = ulAddr;
		return true;
	}

	hostent * pcHost = gethostbyname( clean.c_str() );
	if ( pcHost && pcHost->h_addr_list && pcHost->h_addr_list[0] )
	{
		ulOutAddr = *( (ULONG *)pcHost->h_addr_list[0] );
		return true;
	}
	return false;
}


CGameWorld::CGameWorld()
{
	pcWorld = NULL;
}



BOOL CGameWorld::Init()
{
	ULONG ulFPTSeasonal		= inet_addr( IP_FORTRESS_SEASONAL );
	ULONG ulFPTMain			= inet_addr(IP_FORTRESS_MAIN);
	ULONG ulFPTDev			= inet_addr(IP_FORTRESS_DEV);
	USHORT uHostPort		= 10009;
	std::string strShortName = "PT EU";

	// Read dynamic endpoint written by the launcher ([Network] section in game.ini)
	INI::CReader cReader( "game.ini" );
	std::string strHostIP = cReader.ReadString( "Network", "HostIP" );
	ULONG ulCustomIP = INADDR_NONE;
	if ( ResolveHostIPv4( strHostIP, ulCustomIP ) )
	{
		ulFPTMain		= ulCustomIP;
		ulFPTSeasonal	= ulCustomIP;
		ulFPTDev		= ulCustomIP;
	}

	int iCustomPort = cReader.ReadInt( "Network", "Port", 10009 );
	if ( iCustomPort > 0 && iCustomPort <= 65535 )
	{
		uHostPort = (USHORT)iCustomPort;
	}

	std::string strServerName = cReader.ReadString( "Network", "ServerName" );
	if ( !strServerName.empty() )
	{
		strShortName = strServerName;
	}

#ifdef SKILLS_TESTING_TEMP
	vWorlds.push_back( new CWorld( WORLDID_None,	 "None",		0x00000000,					0,	   "",	       "",              "",  0x00000000,    0x00000000 ) ); // edit chaos
	vWorlds.push_back( new CWorld( WORLDID_Seasonal, "Seasonal",	ulFPTSeasonal,		uHostPort, GAME_NAME, strShortName, "Pristontale.eu", ulFPTMain,		ulFPTMain ) );
#else
	vWorlds.push_back( new CWorld( WORLDID_None,	 "None",		0x00000000,		0,	   "",	"", "", 0x00000000, 0x00000000 ) ); // edit chaos
	vWorlds.push_back( new CWorld( WORLDID_Babel,	 "Babel",	 ulFPTMain,		uHostPort, GAME_NAME, strShortName, "Pristontale.eu", ulFPTMain,		ulFPTMain ) );
	vWorlds.push_back( new CWorld( WORLDID_Seasonal, "Seasonal", ulFPTSeasonal,	uHostPort, GAME_NAME, strShortName, "Pristontale.eu", ulFPTSeasonal, ulFPTSeasonal ) ); 
#endif

	vWorlds.push_back( new CWorld( WORLDID_Dev,		"Dev",		ulFPTDev,		uHostPort, GAME_NAME, strShortName, "Pristontale.eu", ulFPTDev,		ulFPTDev ) );


#if defined (SEASONAL_IS_ACTIVE) || defined (SKILLS_TESTING_TEMP)
	SetWorld( WORLDID_Seasonal );
#elif defined (DEV_MODE)
	SetWorld( WORLDID_Dev );
#else
	SetWorld( WORLDID_Babel );
#endif

	return TRUE;
}

void CGameWorld::Shutdown()
{
	for ( vector<CWorld*>::iterator it = vWorlds.begin(); it != vWorlds.end(); it++ )
	{
		CWorld * p = *it;

		SAFE_DELETE( p );
	}
	vWorlds.clear();

	pcWorld = NULL;
}

void CGameWorld::Apply()
{
	if ( GetWorld() )
		SOCKETGAME->SetIPPort( GetWorld()->GetIP().c_str(), GetWorld()->GetPort() );
}

void CGameWorld::SetWorld( EWorldID iWorldID )
{
	for ( vector<CWorld*>::iterator it = vWorlds.begin(); it != vWorlds.end(); it++ )
	{
		CWorld * p = *it;

		if ( p->GetWorldID() == iWorldID )
		{
			pcWorld = p;
			return;
		}
	}

	pcWorld = NULL;
}

void CGameWorld::SetWorld( string strWorld )
{
	for ( vector<CWorld*>::iterator it = vWorlds.begin(); it != vWorlds.end(); it++ )
	{
		CWorld * p = *it;

		if ( p->GetName().compare( strWorld ) == 0 )
		{
			pcWorld = p;
			return;
		}
	}

	SetWorld( WORLDID_None );
}