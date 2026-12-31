/*
	Slide bug investigation.

	A player who is hit while in the air keeps (almost) full horizontal speed when he lands and slides, because the
	damage knockback sets PMF_TIME_KNOCKBACK: PM_Friction then skips all ground friction, and the jump land slowdown
	(Jump_ActivateSlowdown / Jump_ApplySlowdown) is suppressed while pm_time is set by the knockback.

	This mod drives the measurement: it logs the player horizontal speed every frame (SPEED <time> <speed> <z>) and,
	on a case, applies a real horizontal knockback with finishPlayerDamage, either while standing on the ground
	("ground": the normal, intended knockback push) or after the player jumped and is in the air ("air": the bug).
*/

#include maps\mp\gametypes\global\_global;
#include maps\mp\gametypes\_test;

main()
{
	init("test_slide");
	level.test_onReady = ::onReady;
}

onReady()
{
	self endon("disconnect");

	self.maxhealth = 100000;
	self.health = self.maxhealth;

	self thread speedLogger();
	self thread caseLoop();

	testLog("SLIDEREADY " + getTime() + " z=" + int(self.origin[2]));
}

speedLogger()
{
	self endon("disconnect");

	prev = self.origin;
	prevT = getTime();
	for(;;)
	{
		wait 0.05;
		now = getTime();
		dt = now - prevT;
		if(dt < 1)
			dt = 1;
		flatNow = (self.origin[0], self.origin[1], 0);
		flatPrev = (prev[0], prev[1], 0);
		hspeed = distance(flatNow, flatPrev) * 1000 / dt;
		testLog("SPEED " + now + " " + int(hspeed) + " " + int(self.origin[2]));
		prev = self.origin;
		prevT = now;
	}
}

caseLoop()
{
	self endon("disconnect");
	for(;;)
	{
		id = waitCase();
		testLog("CASE " + id + " " + getTime() + " z=" + int(self.origin[2]));
		if(id == "air")
			self thread hit(true, 15);			// small push: shows the lost land slowdown, not the knockback
		else if(id == "ground")
			self thread hit(false, 250);		// a real knockback: shows the normal on-ground skid is preserved
	}
}

hit(waitForAir, damage)
{
	self endon("disconnect");

	if(waitForAir)
	{
		baseZ = self.origin[2];
		t0 = getTime();
		while(self.origin[2] < baseZ + 24)
		{
			if(getTime() - t0 > 3000)
			{
				testLog("HIT_TIMEOUT " + getTime());
				return;
			}
			wait 0.02;
		}
	}

	forward = anglestoforward(self.angles);
	dir = (forward[0], forward[1], 0);
	dir = vectornormalize(dir);

	testLog("HIT " + getTime() + " z=" + int(self.origin[2]) + " dmg=" + damage + " dirx=" + int(dir[0] * 100) + " diry=" + int(dir[1] * 100));
	self finishPlayerDamage(self, self, damage, 0, "MOD_RIFLE_BULLET", "kar98k_mp", self.origin, dir, "none", 0);
}
