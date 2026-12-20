#include "movement.h"

#include "fly/fly.h"
#include "speed/speed.h"
#include "jump/jump.h"
#include "tickrate/tickrate.h"
#include "bhop/bhop.h"

#include <thread>

void movement::run()
{
	std::thread(fly::run).detach();
	std::thread(speed::run).detach();
	std::thread(jump::run).detach();
	std::thread(bhop::run).detach();
	tickrate::run();
}
