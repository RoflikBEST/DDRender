// This file can be included several times.

#ifndef CONFIG_DOMAIN
#error "CONFIG_DOMAIN macro not defined"
#define CONFIG_DOMAIN(Name, ConfigPath, HasVars) ;
#endif

CONFIG_DOMAIN(DDNET, "ddrender.cfg", true)
CONFIG_DOMAIN(TCLIENT, nullptr, true)
CONFIG_DOMAIN(BESTCLIENT, nullptr, true)
CONFIG_DOMAIN(HUDLAYOUT, nullptr, false) // bestclient
CONFIG_DOMAIN(TCLIENTPROFILES, nullptr, false)
CONFIG_DOMAIN(TCLIENTCHATBINDS, nullptr, false)
CONFIG_DOMAIN(TCLIENTWARLIST, nullptr, false)
