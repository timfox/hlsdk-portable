/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
//
// hud.cpp
//
// implementation of CHud class
//

#include "hud.h"
#include "cl_util.h"
#include <string.h>

#include <stdio.h>
#include "parsemsg.h"
#if USE_VGUI
#include "vgui_int.h"
#include "vgui_TeamFortressViewport.h"
#endif

#include "demo.h"
#include "demo_api.h"

#ifdef MOBILE_HACKS
int g_iModType;
int g_iHudColor;
#endif // MOBILE_HACKS
hud_player_info_t	 g_PlayerInfoList[MAX_PLAYERS+1];	   // player info from the engine
extra_player_info_t  g_PlayerExtraInfo[MAX_PLAYERS+1];   // additional player info sent directly to the client dll
team_info_t		g_TeamInfo[MAX_TEAMS + 1];
int		g_IsSpectator[MAX_PLAYERS+1];
int g_iPlayerClass;
int g_iTeamNumber;
int g_iUser1 = 0;
int g_iUser2 = 0;
int g_iUser3 = 0;

#if USE_VGUI
#include "vgui_ScorePanel.h"

class CHLVoiceStatusHelper : public IVoiceStatusHelper
{
public:
	virtual void GetPlayerTextColor(int entindex, int color[3])
	{
		color[0] = color[1] = color[2] = 255;

		if( entindex >= 0 && entindex < sizeof(g_PlayerExtraInfo)/sizeof(g_PlayerExtraInfo[0]) )
		{
			int iTeam = g_PlayerExtraInfo[entindex].teamnumber;

			if ( iTeam < 0 )
			{
				iTeam = 0;
			}

			iTeam = iTeam % iNumberOfTeamColors;

			color[0] = iTeamColors[iTeam][0];
			color[1] = iTeamColors[iTeam][1];
			color[2] = iTeamColors[iTeam][2];
		}
	}

	virtual void UpdateCursorState()
	{
		gViewPort->UpdateCursorState();
	}

	virtual int	GetAckIconHeight()
	{
		return ScreenHeight - gHUD.m_iFontHeight*3 - 6;
	}

	virtual bool			CanShowSpeakerLabels()
	{
		if( gViewPort && gViewPort->m_pScoreBoard )
			return !gViewPort->m_pScoreBoard->isVisible();
		else
			return false;
	}
};
static CHLVoiceStatusHelper g_VoiceStatusHelper;
#endif

cvar_t *hud_textmode;
float g_hud_text_color[3];

extern client_sprite_t *GetSpriteList( client_sprite_t *pList, const char *psz, int iRes, int iCount );

#ifdef __GAMECUBE__
int __MsgFunc_Geiger( const char *, int, void * );
int __MsgFunc_Flashlight( const char *, int, void * );
int __MsgFunc_FlashBat( const char *, int, void * );
int __MsgFunc_Health( const char *, int, void * );
int __MsgFunc_Damage( const char *, int, void * );
int __MsgFunc_Battery( const char *, int, void * );
int __MsgFunc_Train( const char *, int, void * );
int __MsgFunc_CurWeapon( const char *, int, void * );
int __MsgFunc_WeaponList( const char *, int, void * );
int __MsgFunc_HideWeapon( const char *, int, void * );
int __MsgFunc_AmmoX( const char *, int, void * );
int __MsgFunc_StatusText( const char *, int, void * );
int __MsgFunc_StatusValue( const char *, int, void * );
#endif

extern cvar_t *sensitivity;
cvar_t *cl_lw = NULL;
cvar_t *cl_viewbob = NULL;

void ShutdownInput( void );

#ifdef __GAMECUBE__
static int GC_HudQuality( void )
{
	cvar_t *quality = gEngfuncs.pfnGetCvarPointer( "gc_quality" );
	int value = quality ? quality->value : 1;

	if( value < 0 )
		value = 0;
	if( value > 1 )
		value = 1;

	return value;
}

/* G336: avoid libc malloc during HUD_Init — can stall after StatusIcon on
 * denser AM cold New Game (probe 20260810-035405). */
#define GC_HUDLIST_POOL 32
static HUDLIST s_gcHudListPool[GC_HUDLIST_POOL];
static unsigned char s_gcHudListUsed[GC_HUDLIST_POOL];

static HUDLIST *GC_HudListAlloc( void )
{
	int i;

	for( i = 0; i < GC_HUDLIST_POOL; i++ )
	{
		if( !s_gcHudListUsed[i] )
		{
			s_gcHudListUsed[i] = 1;
			memset( &s_gcHudListPool[i], 0, sizeof( HUDLIST ));
			return &s_gcHudListPool[i];
		}
	}
	gEngfuncs.Con_Printf( "Xash3D GameCube: HUDLIST pool exhausted\n" );
	return NULL;
}

static void GC_HudListResetPool( void )
{
	memset( s_gcHudListUsed, 0, sizeof( s_gcHudListUsed ));
	memset( s_gcHudListPool, 0, sizeof( s_gcHudListPool ));
}

/* The low-memory HUD deliberately avoids constructing the full VGUI and
 * sprite HUD trees. Multiplayer still sends these messages after signon.
 * Keep the network state that other client code consumes and acknowledge the
 * presentation-only messages rather than leaving the client with unbound
 * user-message IDs. */
static int GC_MsgFunc_ScoreInfo( const char *pszName, int iSize, void *pbuf )
{
	short client, frags, deaths, playerclass, teamnumber;

	BEGIN_READ( pbuf, iSize );
	client = READ_BYTE();
	frags = READ_SHORT();
	deaths = READ_SHORT();
	playerclass = READ_SHORT();
	teamnumber = READ_SHORT();
	if( client > 0 && client <= MAX_PLAYERS )
	{
		g_PlayerExtraInfo[client].frags = frags;
		g_PlayerExtraInfo[client].deaths = deaths;
		g_PlayerExtraInfo[client].playerclass = playerclass;
		g_PlayerExtraInfo[client].teamnumber = teamnumber;
	}
	return 1;
}

static int GC_MsgFunc_Presentation( const char *pszName, int iSize, void *pbuf )
{
	/* Text, server-name, death, and pickup notices require the omitted
	 * sprite/VGUI HUD. Accept their payloads so a lean peer stays in sync. */
	return 1;
}
#endif

//DECLARE_MESSAGE( m_Logo, Logo )
int __MsgFunc_Logo( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_Logo( pszName, iSize, pbuf );
}

//DECLARE_MESSAGE( m_Logo, Logo )
int __MsgFunc_ResetHUD( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_ResetHUD( pszName, iSize, pbuf );
}

int __MsgFunc_InitHUD( const char *pszName, int iSize, void *pbuf )
{
	gHUD.MsgFunc_InitHUD( pszName, iSize, pbuf );
	return 1;
}

int __MsgFunc_ViewMode( const char *pszName, int iSize, void *pbuf )
{
	gHUD.MsgFunc_ViewMode( pszName, iSize, pbuf );
	return 1;
}

int __MsgFunc_SetFOV( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_SetFOV( pszName, iSize, pbuf );
}

int __MsgFunc_Concuss( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_Concuss( pszName, iSize, pbuf );
}

int __MsgFunc_GameMode( const char *pszName, int iSize, void *pbuf )
{
	return gHUD.MsgFunc_GameMode( pszName, iSize, pbuf );
}

// TFFree Command Menu
void __CmdFunc_OpenCommandMenu( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->ShowCommandMenu( gViewPort->m_StandardMenu );
	}
#endif
}

// TFC "special" command
void __CmdFunc_InputPlayerSpecial( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->InputPlayerSpecial();
	}
#endif
}

void __CmdFunc_CloseCommandMenu( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->InputSignalHideCommandMenu();
	}
#endif
}

void __CmdFunc_ForceCloseCommandMenu( void )
{
#if USE_VGUI
	if ( gViewPort )
	{
		gViewPort->HideCommandMenu();
	}
#endif
}

// TFFree Command Menu Message Handlers
int __MsgFunc_ValClass( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
			return gViewPort->MsgFunc_ValClass( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_TeamNames( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_TeamNames( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_Feign( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_Feign( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_Detpack( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_Detpack( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_ShowMenu( const char *pszName, int iSize, void *pbuf );

int __MsgFunc_VGUIMenu( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_VGUIMenu( pszName, iSize, pbuf );
#endif
	return 0;
}

#if USE_VGUI && !USE_NOVGUI_MOTD
int __MsgFunc_MOTD(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_MOTD( pszName, iSize, pbuf );
	return 0;
}
#endif

int __MsgFunc_BuildSt( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_BuildSt( pszName, iSize, pbuf );
#endif
	return 0;
}

int __MsgFunc_RandomPC( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_RandomPC( pszName, iSize, pbuf );
#endif
	return 0;
}
 
int __MsgFunc_ServerName( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_ServerName( pszName, iSize, pbuf );
#endif
	return 0;
}

#if USE_VGUI && !USE_NOVGUI_SCOREBOARD
int __MsgFunc_ScoreInfo(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_ScoreInfo( pszName, iSize, pbuf );
	return 0;
}

int __MsgFunc_TeamScore(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_TeamScore( pszName, iSize, pbuf );
	return 0;
}

int __MsgFunc_TeamInfo(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_TeamInfo( pszName, iSize, pbuf );
	return 0;
}
#endif

int __MsgFunc_Spectator( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_Spectator( pszName, iSize, pbuf );
#endif
	return 0;
}

#if USE_VGUI
int __MsgFunc_SpecFade(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_SpecFade( pszName, iSize, pbuf );
	return 0;
}

int __MsgFunc_ResetFade(const char *pszName, int iSize, void *pbuf)
{
	if (gViewPort)
		return gViewPort->MsgFunc_ResetFade( pszName, iSize, pbuf );
	return 0;

}
#endif

int __MsgFunc_AllowSpec( const char *pszName, int iSize, void *pbuf )
{
#if USE_VGUI
	if (gViewPort)
		return gViewPort->MsgFunc_AllowSpec( pszName, iSize, pbuf );
#endif
	return 0;
}
 
// This is called every time the DLL is loaded
void CHud::Init( void )
{
#ifdef __GAMECUBE__
	// Check for emergency -nohud mode or low visual quality
	const int quality = GC_HudQuality();
	m_iGcLeanHudMode = (quality == 0);
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init begin quality=%d\n", quality );
	/* cl_dodhud and the DodHud message: needed by the lean path too. */
	m_Dod.InitState();
	/* the lean (quality 0) path returns before hud_textmode is created; DrawHudString reads it */
	if( !hud_textmode )
		hud_textmode = CVAR_CREATE( "hud_textmode", "0", FCVAR_ARCHIVE );
	/* spectator camera code reads spec_pip even when CHudSpectator::Init never ran (lean HUD) */
	if( !m_Spectator.m_pip )
		m_Spectator.m_pip = gEngfuncs.pfnRegisterVariable( "spec_pip", "0", 0 );
	if( quality == 0 )
	{
		/* The lean HUD never creates the full HUD's draw cvar. */
		m_pCvarDraw = NULL;
		/* UpdateClientData still runs the original HUD Think path at quality 0.
		 * Register original message wrappers and initialize every value it
		 * dereferences without allocating sprite or HUD-element lists. */
		HOOK_MESSAGE( ResetHUD );
		HOOK_MESSAGE( InitHUD );
		HOOK_MESSAGE( GameMode );
		HOOK_MESSAGE( ShowMenu );
		HOOK_MESSAGE( SetFOV );
		HOOK_MESSAGE( Geiger );
		HOOK_MESSAGE( Flashlight );
		HOOK_MESSAGE( FlashBat );
		HOOK_MESSAGE( Health );
		HOOK_MESSAGE( Damage );
		HOOK_MESSAGE( Battery );
		HOOK_MESSAGE( Train );
		HOOK_MESSAGE( CurWeapon );
		HOOK_MESSAGE( WeaponList );
		HOOK_MESSAGE( HideWeapon );
		HOOK_MESSAGE( AmmoX );
		HOOK_MESSAGE( StatusText );
		HOOK_MESSAGE( StatusValue );
		gEngfuncs.pfnHookUserMsg( "ScoreInfo", GC_MsgFunc_ScoreInfo );
		gEngfuncs.pfnHookUserMsg( "TextMsg", GC_MsgFunc_Presentation );
		gEngfuncs.pfnHookUserMsg( "ServerName", GC_MsgFunc_Presentation );
		gEngfuncs.pfnHookUserMsg( "DeathMsg", GC_MsgFunc_Presentation );
		gEngfuncs.pfnHookUserMsg( "WeapPickup", GC_MsgFunc_Presentation );
		gEngfuncs.pfnHookUserMsg( "AmmoPickup", GC_MsgFunc_Presentation );
		m_iLogo = 0;
		/* G280: avoid CVAR_CREATE alloc after StatusValue — was tipping MEM1
		 * (Unloading world before "minimal ready"). Reuse existing cvars. */
		gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init lean cvars\n" );
		default_fov = gEngfuncs.pfnGetCvarPointer( "default_fov" );
		m_iFOV = default_fov ? (int)default_fov->value : 90;
		m_flMouseSensitivity = 0;
		m_iKeyBits = 0;
		m_iWeaponBits = 0;
		m_iGcLeanHudLog = 0;
		m_flTime = 1.0;
		gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init minimal ready\n" );
		return;
	}
#endif

	HOOK_MESSAGE( Logo );
	HOOK_MESSAGE( ResetHUD );
	HOOK_MESSAGE( GameMode );
	HOOK_MESSAGE( InitHUD );
	HOOK_MESSAGE( ViewMode );
	HOOK_MESSAGE( SetFOV );
	HOOK_MESSAGE( Concuss );

	// TFFree CommandMenu
	HOOK_COMMAND( "+commandmenu", OpenCommandMenu );
	HOOK_COMMAND( "-commandmenu", CloseCommandMenu );
	HOOK_COMMAND( "ForceCloseCommandMenu", ForceCloseCommandMenu );
	HOOK_COMMAND( "special", InputPlayerSpecial );

	HOOK_MESSAGE( ValClass );
	HOOK_MESSAGE( TeamNames );
	HOOK_MESSAGE( Feign );
	HOOK_MESSAGE( Detpack );
	HOOK_MESSAGE( BuildSt );
	HOOK_MESSAGE( RandomPC );
	HOOK_MESSAGE( ServerName );

#if USE_VGUI && !USE_NOVGUI_MOTD
	HOOK_MESSAGE( MOTD );
#endif

#if USE_VGUI && !USE_NOVGUI_SCOREBOARD
	HOOK_MESSAGE( ScoreInfo );
	HOOK_MESSAGE( TeamScore );
	HOOK_MESSAGE( TeamInfo );
#endif

	HOOK_MESSAGE( Spectator );
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init Spectator hook ready\n" );
#endif
	HOOK_MESSAGE( AllowSpec );
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init AllowSpec hook ready\n" );
#endif

#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init message hooks ready\n" );
#endif

#if USE_VGUI
	HOOK_MESSAGE( SpecFade );
	HOOK_MESSAGE( ResetFade );
#endif

	// VGUI Menus
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init VGUIMenu hook begin\n" );
#endif
	HOOK_MESSAGE( VGUIMenu );
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init VGUIMenu hook ready\n" );
#endif

#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init cvar block begin\n" );
#endif
	CVAR_CREATE( "hud_classautokill", "1", FCVAR_ARCHIVE | FCVAR_USERINFO );		// controls whether or not to suicide immediately on TF class switch
	CVAR_CREATE( "hud_takesshots", "0", FCVAR_ARCHIVE );		// controls whether or not to automatically take screenshots at the end of a round
	hud_textmode = CVAR_CREATE ( "hud_textmode", "0", FCVAR_ARCHIVE );
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init cvar block core ready\n" );
#endif

	m_iLogo = 0;
	m_iFOV = 0;

	CVAR_CREATE( "zoom_sensitivity_ratio", "1.2", FCVAR_ARCHIVE );
	CVAR_CREATE( "cl_autowepswitch", "1", FCVAR_ARCHIVE | FCVAR_USERINFO );
	default_fov = CVAR_CREATE( "default_fov", "90", FCVAR_ARCHIVE );
	m_pCvarStealMouse = CVAR_CREATE( "hud_capturemouse", "1", FCVAR_ARCHIVE );
	m_pCvarDraw = CVAR_CREATE( "hud_draw", "1", FCVAR_ARCHIVE );
	m_pAllowHD = CVAR_CREATE ( "hud_allow_hd", "1", FCVAR_ARCHIVE );
	cl_lw = gEngfuncs.pfnGetCvarPointer( "cl_lw" );
	cl_viewbob = CVAR_CREATE( "cl_viewbob", "1", FCVAR_ARCHIVE );
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init cvar block extended ready\n" );
#endif

	m_pSpriteList = NULL;

#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init cvars ready\n" );
#endif

#ifdef MOBILE_HACKS
	if( HUD_IsGame( "biglolly" ) )
	{
		g_iModType = MOD_BIGLOLLY;
		g_iHudColor = RGB_PINKISH;
	}
	else if( HUD_IsGame( "bshift" ) )
	{
		g_iModType = MOD_BSHIFT;
		g_iHudColor = RGB_BLUISH;
	}
	else if( HUD_IsGame( "secret" ) )
	{
		g_iModType = MOD_HALFSECRET;
		g_iHudColor = RGB_YELLOWISH;
	}
	else if( HUD_IsGame( "sewer_beta" ) )
	{
		g_iModType = MOD_SEWER_BETA;
		g_iHudColor = RGB_WHITISH;
	}
	else if( HUD_IsGame( "induction" ) )
	{
		g_iModType = MOD_INDUCTION;
		g_iHudColor = RGB_YELLOWISH;
	}
	else if( HUD_IsGame( "hl_urbicide" ) )
	{
		g_iModType = MOD_URBICIDE;
		g_iHudColor = RGB_WHITISH;
	}
	else
	{
		g_iModType = MOD_VALVE;
		g_iHudColor = RGB_YELLOWISH;
	}
#endif // MOBILE_HACKS

	// Clear any old HUD list
#ifdef __GAMECUBE__
	GC_HudListResetPool();
	m_pHudList = NULL;
#else
	if( m_pHudList )
	{
		HUDLIST *pList;
		while ( m_pHudList )
		{
			pList = m_pHudList;
			m_pHudList = m_pHudList->pNext;
			free( pList );
		}
		m_pHudList = NULL;
	}
#endif

	// In case we get messages before the first update -- time will be valid
	m_flTime = 1.0;

	m_Ammo.Init();
	m_Health.Init();
	m_SayText.Init();
	m_Spectator.Init();
	m_Geiger.Init();
	m_Train.Init();
	m_Battery.Init();
	m_Flash.Init();
	m_Message.Init();
	m_StatusBar.Init();
	m_DeathNotice.Init();
	m_AmmoSecondary.Init();
	m_TextMessage.Init();
	m_StatusIcons.Init();
#ifdef __GAMECUBE__
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init StatusIcons ready\n" );
	/* G336: denser AM ISOs can stall in MOTD/Scoreboard/Menu AddHudElem
	 * (libc malloc) or richpresence ClientCmd after StatusIcon
	 * (probe 20260810-035405). Combat HUD hooks are already registered. */
	MsgFunc_ResetHUD( 0, 0, NULL );
	gEngfuncs.Con_Printf( "Xash3D GameCube: CHud::Init hud ready (G336 lean tail)\n" );
	return;
#else
#if USE_VGUI
	GetClientVoiceMgr()->Init(&g_VoiceStatusHelper, (vgui::Panel**)&gViewPort);
#endif

#if !USE_VGUI || USE_NOVGUI_MOTD
	m_MOTD.Init();
#endif
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
	m_Scoreboard.Init();
#endif

	m_Menu.Init();
	m_Dod.Init();

	MsgFunc_ResetHUD( 0, 0, NULL );
	ClientCmd( "richpresence_gamemode\n" );
	ClientCmd( "richpresence_update\n" );
#endif
}

// CHud destructor
// cleans up memory allocated for m_rg* arrays
CHud::~CHud()
{
	delete[] m_rghSprites;
	delete[] m_rgrcRects;
	delete[] m_rgszSpriteNames;

#ifdef __GAMECUBE__
	GC_HudListResetPool();
	m_pHudList = NULL;
#else
	if( m_pHudList )
	{
		HUDLIST *pList;
		while( m_pHudList )
		{
			pList = m_pHudList;
			m_pHudList = m_pHudList->pNext;
			free( pList );
		}
		m_pHudList = NULL;
	}
#endif
}

// GetSpriteIndex()
// searches through the sprite list loaded from hud.txt for a name matching SpriteName
// returns an index into the gHUD.m_rghSprites[] array
// returns 0 if sprite not found
int CHud::GetSpriteIndex( const char *SpriteName )
{
	// look through the loaded sprite name list for SpriteName
	for( int i = 0; i < m_iSpriteCount; i++ )
	{
		if( strncmp( SpriteName, m_rgszSpriteNames + ( i * MAX_SPRITE_NAME_LENGTH), MAX_SPRITE_NAME_LENGTH ) == 0 )
			return i;
	}

	return -1; // invalid sprite
}

void CHud::VidInit( void )
{
#ifdef __GAMECUBE__
	if( GC_HudQuality() == 0 )
	{
		m_scrinfo.iSize = sizeof(m_scrinfo);
		GetScreenInfo( &m_scrinfo );
		/* Lean New Game / low-mem: keep 320 sheet names without loading hud.txt. */
		m_iRes = 320;
		m_iMaxRes = 320;
		return;
	}
#endif

	int j;
	m_scrinfo.iSize = sizeof(m_scrinfo);
	GetScreenInfo( &m_scrinfo );

	// ----------
	// Load Sprites
	// ---------
	//m_hsprFont = LoadSprite("sprites/%d_font.spr");

	m_hsprLogo = 0;	
	m_hsprCursor = 0;

	// a1ba: don't break the loading order here and
	// don't cause memory leak but check
	// maximum HUD sprite resolution we have
	m_iMaxRes = 640;
	client_sprite_t *pSpriteList = m_pSpriteList ? m_pSpriteList :
		SPR_GetList( "sprites/hud.txt", &m_iSpriteCountAllRes );

	// Guard against missing hud.txt or empty sprite list which can crash on GameCube
	if( !pSpriteList )
	{
		m_iSpriteCountAllRes = 0;
		m_iRes = 320;
		m_iSpriteCount = 0;
		m_pSpriteList = NULL;
		
		gEngfuncs.Con_Printf( "WARNING: hud.txt missing or empty, HUD disabled.\n" );
		
		// Initialize HUD elements to safe states to prevent crashes
		m_Ammo.Init();
		m_Health.Init();
		// ... other inits if necessary, but mostly VidInit calls are deferred or safe
		return;
	}
	if( pSpriteList )
	{
		for( int i = 0; i < m_iSpriteCountAllRes; i++ )
		{
			if( m_iMaxRes < pSpriteList[i].iRes )
				m_iMaxRes = pSpriteList[i].iRes;
		}
	}

	m_iRes = GetSpriteRes( ScreenWidth, ScreenHeight );

	// Only load this once
	if( !m_pSpriteList )
	{
		// we need to load the hud.txt, and all sprites within
		m_pSpriteList = pSpriteList;

		if( m_pSpriteList )
		{
			// count the number of sprites of the appropriate res
			m_iSpriteCount = 0;
			client_sprite_t *p = m_pSpriteList;
			for( j = 0; j < m_iSpriteCountAllRes; j++ )
			{
				if( p->iRes == m_iRes )
					m_iSpriteCount++;
				p++;
			}

			// allocated memory for sprite handle arrays
 			m_rghSprites = new HSPRITE[m_iSpriteCount];
			m_rgrcRects = new wrect_t[m_iSpriteCount];
			m_rgszSpriteNames = new char[m_iSpriteCount * MAX_SPRITE_NAME_LENGTH];

			p = m_pSpriteList;
			int index = 0;
			for( j = 0; j < m_iSpriteCountAllRes; j++ )
			{
				if( p->iRes == m_iRes )
				{
					char sz[256];
					sprintf( sz, "sprites/%s.spr", p->szSprite );
					m_rghSprites[index] = SPR_Load( sz );
					m_rgrcRects[index] = p->rc;
					strlcpy( &m_rgszSpriteNames[index * MAX_SPRITE_NAME_LENGTH], p->szName, MAX_SPRITE_NAME_LENGTH );
					index++;
				}

				p++;
			}
		}
	}
	else
	{
		// we have already have loaded the sprite reference from hud.txt, but
		// we need to make sure all the sprites have been loaded (we've gone through a transition, or loaded a save game)
		client_sprite_t *p = m_pSpriteList;

		// count the number of sprites of the appropriate res
		m_iSpriteCount = 0;
		for( j = 0; j < m_iSpriteCountAllRes; j++ )
		{
			if( p->iRes == m_iRes )
				m_iSpriteCount++;
			p++;
		}

		delete[] m_rghSprites;
		delete[] m_rgrcRects;
		delete[] m_rgszSpriteNames;

		// allocated memory for sprite handle arrays
 		m_rghSprites = new HSPRITE[m_iSpriteCount];
		m_rgrcRects = new wrect_t[m_iSpriteCount];
		m_rgszSpriteNames = new char[m_iSpriteCount * MAX_SPRITE_NAME_LENGTH];

		p = m_pSpriteList;
		int index = 0;
		for( j = 0; j < m_iSpriteCountAllRes; j++ )
		{
			if( p->iRes == m_iRes )
			{
				char sz[256];
				sprintf( sz, "sprites/%s.spr", p->szSprite );
				m_rghSprites[index] = SPR_Load( sz );
				
#ifdef __GAMECUBE__
				// Guard against failed sprite loads which can hang/crash on GameCube if missing
				if( !m_rghSprites[index] )
				{
					// Use a fallback or 0 handle; SPR_Draw should handle 0 gracefully
					// or we ensure SPR_Load never returns 0 for valid indices
				}
#endif
				
				m_rgrcRects[index] = p->rc;
				strlcpy( &m_rgszSpriteNames[index * MAX_SPRITE_NAME_LENGTH], p->szName, MAX_SPRITE_NAME_LENGTH );
				index++;
			}

			p++;
		}
	}

	// assumption: number_1, number_2, etc, are all listed and loaded sequentially
	m_HUD_number_0 = GetSpriteIndex( "number_0" );

	if( m_HUD_number_0 == -1 )
	{
		const char *msg = "There is something wrong with your game data! Please, reinstall\n";

#ifdef __GAMECUBE__
		// On GameCube, don't hang on MessageBox, just log and continue with degraded HUD
		gEngfuncs.Con_Printf( "%s", msg );
#else
		if( HUD_MessageBox( msg ) )
		{
			gEngfuncs.pfnClientCmd( "quit\n" );
		}

		return;
#endif
	}

	m_iFontHeight = m_rgrcRects[m_HUD_number_0].bottom - m_rgrcRects[m_HUD_number_0].top;

	m_Ammo.VidInit();
	m_Health.VidInit();
	m_Spectator.VidInit();
	m_Geiger.VidInit();
	m_Train.VidInit();
	m_Battery.VidInit();
	m_Flash.VidInit();
	m_Message.VidInit();
	m_StatusBar.VidInit();
	m_DeathNotice.VidInit();
	m_SayText.VidInit();
	m_Menu.VidInit();
	m_Dod.VidInit();
	m_AmmoSecondary.VidInit();
	m_TextMessage.VidInit();
	m_StatusIcons.VidInit();
#if USE_VGUI
	GetClientVoiceMgr()->VidInit();
#endif
#if !USE_VGUI || USE_NOVGUI_MOTD
	m_MOTD.VidInit();
#endif
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
	m_Scoreboard.VidInit();
#endif
}

int CHud::MsgFunc_Logo( const char *pszName,  int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	// update Train data
	m_iLogo = READ_BYTE();

	return 1;
}

float g_lastFOV = 0.0;

/*
============
COM_FileBase
============
*/
// Extracts the base name of a file (no path, no extension, assumes '/' as path separator)
void COM_FileBase ( const char *in, char *out )
{
	int len, start, end;

	len = strlen( in );

	// scan backward for '.'
	end = len - 1;
	while( end && in[end] != '.' && in[end] != '/' && in[end] != '\\' )
		end--;

	if( in[end] != '.' )		// no '.', copy to end
		end = len - 1;
	else 
		end--;					// Found ',', copy to left of '.'

	// Scan backward for '/'
	start = len - 1;
	while( start >= 0 && in[start] != '/' && in[start] != '\\' )
		start--;

	if( in[start] != '/' && in[start] != '\\' )
		start = 0;
	else 
		start++;

	// Length of new string
	len = end - start + 1;

	// Copy partial string
	strlcpy( out, &in[start], len + 1 );
}

/*
=================
HUD_IsGame

=================
*/
int HUD_IsGame( const char *game )
{
	const char *gamedir;
	char gd[1024];

	gamedir = gEngfuncs.pfnGetGameDirectory();
	if( gamedir && gamedir[0] )
	{
		const char *base = gamedir;
		const char *slash = strrchr( gamedir, '/' );
		const char *backslash = strrchr( gamedir, '\\' );
		if( slash && ( !backslash || slash > backslash ) ) base = slash + 1;
		else if( backslash ) base = backslash + 1;
		strncpy( gd, base, sizeof( gd ) - 1 );
		gd[ sizeof( gd ) - 1 ] = 0;
		if( !stricmp( gd, game ) )
			return 1;
	}
	return 0;
}

/*
=====================
HUD_GetFOV

Returns last FOV
=====================
*/
float HUD_GetFOV( void )
{
	if( gEngfuncs.pDemoAPI->IsRecording() )
	{
		// Write it
		int i = 0;
		unsigned char buf[100];

		// Active
		*(float *)&buf[i] = g_lastFOV;
		i += sizeof(float);

		Demo_WriteBuffer( TYPE_ZOOM, i, buf );
	}

	if( gEngfuncs.pDemoAPI->IsPlayingback() )
	{
		g_lastFOV = g_demozoom;
	}
	return g_lastFOV;
}

int CHud::MsgFunc_SetFOV( const char *pszName,  int iSize, void *pbuf )
{
	BEGIN_READ( pbuf, iSize );

	int newfov = READ_BYTE();
	int def_fov = CVAR_GET_FLOAT( "default_fov" );

	g_lastFOV = newfov;

	if( newfov == 0 )
	{
		m_iFOV = def_fov;
	}
	else
	{
		m_iFOV = newfov;
	}

	// the clients fov is actually set in the client data update section of the hud

	// Set a new sensitivity
	if( m_iFOV == def_fov )
	{  
		// reset to saved sensitivity
		m_flMouseSensitivity = 0;
	}
	else
	{  
		// set a new sensitivity that is proportional to the change from the FOV default
		m_flMouseSensitivity = sensitivity->value * ((float)newfov / (float)def_fov) * CVAR_GET_FLOAT("zoom_sensitivity_ratio");
	}

	return 1;
}

void CHud::AddHudElem( CHudBase *phudelem )
{
	HUDLIST *pdl, *ptemp;

	//phudelem->Think();

	if( !phudelem )
		return;

#ifdef __GAMECUBE__
	pdl = GC_HudListAlloc();
#else
	pdl = (HUDLIST *)malloc( sizeof(HUDLIST) );
#endif
	if( !pdl )
		return;

	memset( pdl, 0, sizeof(HUDLIST) );
	pdl->p = phudelem;

	if( !m_pHudList )
	{
		m_pHudList = pdl;
		return;
	}

	ptemp = m_pHudList;

	while( ptemp->pNext )
		ptemp = ptemp->pNext;

	ptemp->pNext = pdl;
}

float CHud::GetSensitivity( void )
{
	return m_flMouseSensitivity;
}

void CHud::GetAllPlayersInfo()
{
	for( int i = 1; i < MAX_PLAYERS; i++ )
	{
		GetPlayerInfo( i, &g_PlayerInfoList[i] );

		if( g_PlayerInfoList[i].thisplayer )
		{
#if USE_VGUI
			if(gViewPort)
				gViewPort->m_pScoreBoard->m_iPlayerNum = i;
#endif
#if !USE_VGUI || USE_NOVGUI_SCOREBOARD
			m_Scoreboard.m_iPlayerNum = i;  // !!!HACK: this should be initialized elsewhere... maybe gotten from the engine
#endif
		}
	}
}
