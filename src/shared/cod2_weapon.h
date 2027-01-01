#ifndef COD2_WEAPON_H
#define COD2_WEAPON_H

#include <stddef.h>

#include "shared.h"

// weaponDef_t::offhandClass, 0 = not an offhand weapon
#define OFFHAND_CLASS_FRAG			1		// BUTTON_FRAG in PM_Weapon_CheckForOffHand
#define OFFHAND_CLASS_SMOKE			2		// BUTTON_SMOKE

// weaponDef_t::weaponType
#define WEAPTYPE_BULLET				0

// Weapon definition loaded from a weapon file (weapons/mp/kar98k_mp), the fields are in the order of the
// weapon field table (0x005db8a4 on Windows). Mirrors struct weaponDef of the Binary Ninja databases.
typedef struct weaponDef_s
{
	const char *szInternalName;
	const char *displayName;			// localization reference
	const char *overlayName;
	const char *gunModel;
	const char *handModel;
	const char *XAnims[23];
	const char *modeName;
	int playerAnimType;
	int weaponType;						// 3 = binoculars
	int weaponClass;
	unsigned int weaponSlot;
	int offhandClass;					// OFFHAND_CLASS_*
	int slotStackable;
	int stance;
	const char *viewFlashEffect;
	const char *worldFlashEffect;
	const char *pickupSound;
	const char *ammoPickupSound;
	const char *projectileSound;
	const char *pullbackSound;
	const char *fireSound;
	const char *fireSoundPlayer;
	const char *loopFireSound;
	const char *loopFireSoundPlayer;
	const char *stopFireSound;
	const char *stopFireSoundPlayer;
	const char *lastShotSound;
	const char *lastShotSoundPlayer;
	const char *meleeSwipeSound;
	const char *rechamberSound;
	const char *rechamberSoundPlayer;
	const char *reloadSound;
	const char *reloadSoundPlayer;
	const char *reloadEmptySound;
	const char *reloadEmptySoundPlayer;
	const char *reloadStartSound;
	const char *reloadStartSoundPlayer;
	const char *reloadEndSound;
	const char *reloadEndSoundPlayer;
	const char *raiseSound;
	const char *altSwitchSound;
	const char *putawaySound;
	const char *noteTrackSoundA;
	const char *noteTrackSoundB;
	const char *noteTrackSoundC;
	const char *noteTrackSoundD;
	const char *shellEjectEffect;
	const char *lastShotEjectEffect;
	const char *reticleCenter;
	const char *reticleSide;
	int reticleCenterSize;
	int reticleSideSize;
	int reticleMinOfs;
	float standMoveF;
	float standMoveR;
	float standMoveU;
	float standRotP;
	float standRotY;
	float standRotR;
	float duckedOfsF;
	float duckedOfsR;
	float duckedOfsU;
	float duckedMoveF;
	float duckedMoveR;
	float duckedMoveU;
	float duckedRotP;
	float duckedRotY;
	float duckedRotR;
	float proneOfsF;
	float proneOfsR;
	float proneOfsU;
	float proneMoveF;
	float proneMoveR;
	float proneMoveU;
	float proneRotP;
	float proneRotY;
	float proneRotR;
	float posMoveRate;
	float posProneMoveRate;
	float standMoveMinSpeed;
	float duckedMoveMinSpeed;
	float proneMoveMinSpeed;
	float posRotRate;
	float posProneRotRate;
	float standRotMinSpeed;
	float duckedRotMinSpeed;
	float proneRotMinSpeed;
	const char *worldModel;
	const char *hudIcon;				// material of the HUD
	const char *modeIcon;
	int startAmmo;
	char *ammoName;
	int ammoIndex;						// index to ps.ammo (reserve)
	char *clipName;
	int clipIndex;						// index to ps.ammoclip
	int maxAmmo;
	int clipSize;
	int shotCount;
	const char *sharedAmmoCapName;
	int sharedAmmoCapIndex;
	int sharedAmmoCap;
	int damage;
	int playerDamage;
	int meleeDamage;
	int damageType;
	int fireDelay;
	int meleeDelay;
	int fireTime;
	int rechamberTime;
	int rechamberBoltTime;
	int holdFireTime;
	int meleeTime;
	int reloadTime;
	int reloadEmptyTime;
	int reloadAddTime;
	int reloadStartTime;
	int reloadStartAddTime;
	int reloadEndTime;
	int dropTime;
	int raiseTime;
	int altDropTime;
	int altRaiseTime;
	int quickDropTime;
	int quickRaiseTime;
	int fuseTime;
	float autoAimRange;
	float slowdownAimRange;
	float slowdownAimRangeAds;
	float lockonAimRange;
	float lockonAimRangeAds;
	float enemyCrosshairRange;
	float moveSpeedScale;
	float adsZoomFov;					// fov when fully zoomed
	float adsZoomInFrac;				// last part of the ADS transition in which the fov zooms in
	float adsZoomOutFrac;				// the same for the transition back to the hip
	const char *adsOverlayShader;		// material of the scope overlay, "" = no scope
	int adsOverlayReticle;
	float adsOverlayWidth;
	float adsOverlayHeight;
	float adsBobFactor;
	float adsViewBobMult;
	float hipSpreadStandMin;
	float hipSpreadDuckedMin;
	float hipSpreadProneMin;
	float hipSpreadMax;
	float hipSpreadDuckedMax;
	float hipSpreadProneMax;
	float hipSpreadDecayRate;
	float hipSpreadFireAdd;
	float hipSpreadTurnAdd;
	float hipSpreadMoveAdd;
	float hipSpreadDuckedDecay;
	float hipSpreadProneDecay;
	float hipReticleSidePos;
	int adsTransInTime;
	int adsTransOutTime;
	float adsIdleAmount;
	float hipIdleAmount;
	float adsIdleSpeed;
	float hipIdleSpeed;
	float idleCrouchFactor;
	float idleProneFactor;
	float gunMaxPitch;
	float gunMaxYaw;
	float swayMaxAngle;
	float swayLerpSpeed;
	float swayPitchScale;
	float swayYawScale;
	float swayHorizScale;
	float swayVertScale;
	float swayShellShockScale;
	float adsSwayMaxAngle;
	float adsSwayLerpSpeed;
	float adsSwayPitchScale;
	float adsSwayYawScale;
	float adsSwayHorizScale;
	float adsSwayVertScale;
	int rifleBullet;
	int armorPiercing;
	int semiAuto;
	int boltAction;
	int aimDownSight;					// the weapon can be aimed down the sights
	int rechamberWhileAds;
	float adsViewErrorMin;
	float adsViewErrorMax;
	int cookOffHold;
	int clipOnly;
	int wideListIcon;
	int adsFire;
	const char *killIcon;				// material of the killfeed
	int wideKillIcon;					// the kill icon is 2:1 (twice as wide)
	int flipKillIcon;					// the kill icon is horizontally flipped
	int noPartialReload;
	int segmentedReload;
	int reloadAmmoAdd;
	int reloadStartAdd;
	const char *altWeapon;
	unsigned int altWeaponIndex;
	int dropAmmoMin;
	int dropAmmoMax;
	int explosionRadius;
	int explosionInnerDamage;
	int explosionOuterDamage;
	int projectileSpeed;
	int projectileSpeedUp;
	const char *projectileModel;
	int projExplosionType;
	const char *projExplosionEffect;
	const char *projExplosionSound;
	int projImpactExplode;
	float parallelBounce[23];
	float perpendicularBounce[23];
	const char *projTrailEffect;
	int projectileDLight;
	float projectileRed;
	float projectileGreen;
	float projectileBlue;
	float adsAimPitch;
	float adsCrosshairInFrac;
	float adsCrosshairOutFrac;
	int adsGunKickReducedKickBullets;
	float adsGunKickReducedKickPercent;
	float adsGunKickPitchMin;
	float adsGunKickPitchMax;
	float adsGunKickYawMin;
	float adsGunKickYawMax;
	float adsGunKickAccel;
	float adsGunKickSpeedMax;
	float adsGunKickSpeedDecay;
	float adsGunKickStaticDecay;
	float adsViewKickPitchMin;
	float adsViewKickPitchMax;
	float adsViewKickYawMin;
	float adsViewKickYawMax;
	float adsViewKickCenterSpeed;
	float adsViewScatterMin;
	float adsViewScatterMax;
	float adsSpread;
	int hipGunKickReducedKickBullets;
	float hipGunKickReducedKickPercent;
	float hipGunKickPitchMin;
	float hipGunKickPitchMax;
	float hipGunKickYawMin;
	float hipGunKickYawMax;
	float hipGunKickAccel;
	float hipGunKickSpeedMax;
	float hipGunKickSpeedDecay;
	float hipGunKickStaticDecay;
	float hipViewKickPitchMin;
	float hipViewKickPitchMax;
	float hipViewKickYawMin;
	float hipViewKickYawMax;
	float hipViewKickCenterSpeed;
	float hipViewScatterMin;
	float hipViewScatterMax;
	float fightDist;
	float maxDist;
	const char *accuracyGraphName[2];
	float (*accuracyGraphKnots[2])[2];
	int accuracyGraphKnotCount[2];
	int adsReloadTransTime;
	float leftArc;
	float rightArc;
	float topArc;
	float bottomArc;
	float accuracy;
	float aiSpread;
	float playerSpread;
	float minVertTurnSpeed;
	float minHorTurnSpeed;
	float maxVertTurnSpeed;
	float maxHorTurnSpeed;
	float pitchConvergenceTime;
	float yawConvergenceTime;
	float suppressionTime;
	float maxRange;
	float animHorRotateInc;
	float playerPositionDist;
	const char *useHintString;
	const char *dropHintString;
	int useHintStringIndex;
	int dropHintStringIndex;
	float horizViewJitter;
	float vertViewJitter;
	const char *script;
	float OOPosAnimLength[2];
	int minDamage;
	int minPlayerDamage;
	float maxDamageRange;
	float minDamageRange;
	float destabilizationBaseTime;
	float destabilizationTimeReductionRatio;
	float destabilizationAngleMax;
	int destabilizeDistance;
	float locationDamageMultipliers[19];
	const char *fireRumble;
	const char *meleeImpactRumble;
} weaponDef_t;
static_assert(sizeof(weaponDef_t) == 0x604);
static_assert(offsetof(weaponDef_t, displayName) == 0x004);
static_assert(offsetof(weaponDef_t, weaponType) == 0x078);
static_assert(offsetof(weaponDef_t, offhandClass) == 0x084);
static_assert(offsetof(weaponDef_t, hudIcon) == 0x1b8);
static_assert(offsetof(weaponDef_t, ammoIndex) == 0x1c8);
static_assert(offsetof(weaponDef_t, clipIndex) == 0x1d0);
static_assert(offsetof(weaponDef_t, shotCount) == 0x1dc);
static_assert(offsetof(weaponDef_t, damage) == 0x1ec);
static_assert(offsetof(weaponDef_t, adsZoomFov) == 0x268);
static_assert(offsetof(weaponDef_t, adsOverlayShader) == 0x274);
static_assert(offsetof(weaponDef_t, rifleBullet) == 0x31c);
static_assert(offsetof(weaponDef_t, armorPiercing) == 0x320);
static_assert(offsetof(weaponDef_t, aimDownSight) == 0x32c);
static_assert(offsetof(weaponDef_t, killIcon) == 0x34c);
static_assert(offsetof(weaponDef_t, minDamage) == 0x590);
static_assert(offsetof(weaponDef_t, maxDamageRange) == 0x598);
static_assert(offsetof(weaponDef_t, minDamageRange) == 0x59c);
static_assert(offsetof(weaponDef_t, rechamberBoltTime) == 0x20c);
static_assert(offsetof(weaponDef_t, reloadTime) == 0x218);
static_assert(offsetof(weaponDef_t, reloadStartAddTime) == 0x228);
static_assert(offsetof(weaponDef_t, boltAction) == 0x328);

// ps.weaponstate
#define WEAPON_READY                    0
#define WEAPON_FIRING                   3       // ps.weaponTime: the rest of fireTime

// ps.weaponstate while the weapon is reloaded (PM_Weapon). The "interrupt" states: fire was pressed, a segmented
// reload ends after the current round.
#define WEAPON_RELOADING                5
#define WEAPON_RELOADING_INTERUPT       6
#define WEAPON_RELOAD_START             7
#define WEAPON_RELOAD_START_INTERUPT    8

// Weapon definitions, index 1 .. bg_numWeapons (0 = no weapon). BG_GetWeaponDef is inlined in the Windows build.
#define bg_weaponDefs                 (*((weaponDef_t* (*)[0x80])ADDR(0x01728200, 0x086270a0)))
#define bg_numWeapons                 (*((int*)ADDR(0x019a1c74, 0x08627080)))   // BG_GetNumWeapons

// Which hit part of a player wins when the locational trace hits more parts
#define riflePriorityMap              ((unsigned char*)ADDR(0x005dca38, 0x08187c1f))
#define bulletPriorityMap             ((unsigned char*)ADDR(0x005dca24, 0x08187c0c))

// Parameters of the fired weapon, passed to the bullet functions
struct weaponParms
{
	float forward[3];
	float right[3];
	float up[3];
	float muzzleTrace[3];
	float gunForward[3];
	weaponDef_t* weapDef;
};

#endif
