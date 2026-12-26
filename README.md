# Archipelago Module

This module allows you to participate in an Archipelago Randomizer, with the compainion [AP World](https://github.com/GetBoofed/WrathoftheLichKingArchipelago).  This is still in an early stage, so expect bugs. That being said, on my testing run I did not run into any problems. Deathlink is working as well, both recieving and sending.

The point of this randomizer is a heroic dungeon gauntlet. You will start with one random dungeon unlocked and your goal is to complete each one, and optionally the "Hard Mode" achievements (i.e the Glory of the Hero achievements + some more), for checks. The AP world README has more info on this.

In order to begin playing in an AP game, get on a level 80 character, either a new one or one that you have reset the achievements on, and type the start command: `.archi start`. You will be locked out of all WotLK dungeons that you do not have the unlock item for. These unlock items are found throughout the multiworld. Using `.archi stop` removes your character from the AP game and stops sending checks, but allows normal entry to dungeons again.

This module was built and tested on Linux and a Docker install of AzerothCore. Please let me know if you run into issues on other OS's or install types.

## Install

Just like a normal module.
```
cd azerothcore-wotlk/modules
git clone https://github.com/GetBoofed/mod-archipelago.git
```

This module was tested in a normal AzerothCore install and a PlayerBots install.

Once everything is built and ready to launch, don't forget to set your configs. I'd recommend increasing the `AccountInstancesPerHour = 5` in worldserver.conf to something higher.

## Important Notes

If you restart your server, you MUST use the `.archi start` command again. Your unlock items are saved to the character DB.

When you launch the server, it will begin trying to connect to the AP client. You'll know it worked when both the server and the client print out a confirmation statement. You should disable the module if you plan to play the game normally, so that it doesn't just spam connection attempts in the background every 5 seconds.

If you are running AzerothCore from a Docker Container, you MUST set the `Archipelago.Docker = 1` config and add a docker-compose.override.yml file with the following inside of it.
```
services:
    ac-worldserver:
        extra_hosts:
             - host.docker.internal:host-gateway
```
 
If the module still does not connect to the AP client, you may need to allow port 9876 in your firewall.

## AI Disclosure

This is 100% pure human stupidity in this module. No AI tools used.
