// Made by the map thread (project files territory-map/v59). Not by hand.
// Where the flags of a place stand, the main one last: in open ground, well apart. Tilt: degrees for SetAngle so the ring lies
// along the ground, Lift: how far above the spot its middle goes. A city has four: the gate, two quarters, before its keep.
constexpr FlagSpot kFlagSpots0[] = { // Whiterun
    {{20976, -7503, -3613}, -1.2f, 3.8f, 7.4f},
    {{24816, -7951, -3390}, 0.0f, 0.0f, 1.2f},
    {{24816, -5199, -3003}, -0.2f, 0.3f, 1.1f},
    {{26480, -143, -1741}, -1.7f, 2.4f, -19.3f},
};
constexpr FlagSpot kFlagSpots1[] = { // Windhelm
    {{134163, 35608, -12430}, -8.0f, 0.4f, 2.1f},
    {{134803, 39256, -12072}, -10.9f, -0.9f, -2.8f},
    {{137683, 38104, -12639}, 0.4f, -1.9f, 3.0f},
    {{134867, 41048, -11919}, -3.6f, 0.2f, 14.3f},
};
constexpr FlagSpot kFlagSpots2[] = { // Solitude
    {{-64690, 104712, -8400}, 0.3f, 0.1f, 0.2f},
    {{-62770, 105992, -8412}, -0.1f, 0.5f, 9.7f},
    {{-57330, 106376, -8582}, 1.9f, -3.5f, 22.0f},
    {{-61234, 108616, -7934}, 0.0f, 0.0f, 0.2f},
};
constexpr FlagSpot kFlagSpots3[] = { // Markarth
    {{-174236, 5328, -3346}, -3.1f, -2.3f, -25.6f},
    {{-175132, 1744, -3610}, 1.5f, -1.9f, 12.0f},
    {{-178140, 5584, -2155}, -2.1f, 5.6f, 37.6f},
    {{-178588, 3408, -2179}, 5.4f, -4.0f, -4.4f},
};
constexpr FlagSpot kFlagSpots4[] = { // Riften
    {{174310, -93933, 11124}, 0.7f, -0.2f, 11.1f},
    {{172454, -96365, 11130}, -0.3f, -0.5f, 2.1f},
    {{175526, -97005, 11138}, 0.1f, 1.7f, 5.8f},
    {{173414, -98861, 11137}, 1.0f, -0.6f, 7.6f},
};
constexpr FlagSpot kFlagSpots5[] = { // Falkreath
    {{-31799, -88164, -3156}, -0.4f, -0.9f, 32.9f},
    {{-30583, -86948, -3120}, 0.5f, 2.7f, 9.7f},
    {{-28407, -85092, -3131}, 0.4f, -0.3f, 6.4f},
    {{-30455, -89188, -3055}, 3.8f, 3.1f, 31.3f},
};
constexpr FlagSpot kFlagSpots6[] = { // Morthal
    {{-37061, 62036, -13813}, 10.5f, 3.7f, -0.5f},
    {{-39557, 66708, -13868}, -6.5f, -2.3f, -10.3f},
    {{-34565, 65172, -13928}, 1.0f, 4.4f, 8.8f},
    {{-38341, 64404, -13908}, 0.9f, 0.6f, -8.6f},
};
constexpr FlagSpot kFlagSpots7[] = { // Dawnstar
    {{26921, 102874, -13303}, 1.3f, -7.3f, 9.6f},
    {{30217, 104698, -13843}, 5.8f, -0.9f, -2.3f},
    {{31241, 102394, -13301}, 0.9f, 3.3f, 13.1f},
    {{32649, 101114, -13201}, 10.1f, -1.5f, 16.7f},
};
constexpr FlagSpot kFlagSpots8[] = { // Winterhold
    {{110622, 99579, -9026}, 2.4f, 3.7f, 25.9f},
    {{109278, 103931, -9011}, 0.5f, 2.6f, 5.5f},
    {{111390, 102651, -9012}, -0.9f, 3.8f, 7.8f},
    {{109726, 101563, -9023}, 0.0f, -0.6f, -1.6f},
};
constexpr FlagSpot kFlagSpots20[] = { // Riverwood
    {{23537, -41598, -220}, 8.2f, 6.1f, 3.2f},
    {{22065, -44926, -142}, 1.4f, -1.2f, 25.5f},
    {{24625, -45694, -44}, 2.2f, 1.9f, 12.2f},
};
constexpr FlagSpot kFlagSpots21[] = { // Rorikstead
    {{-81540, 6162, -4697}, -6.5f, -8.6f, 35.5f},
    {{-84228, 5650, -4240}, -3.3f, -7.8f, 5.1f},
    {{-84484, 8274, -4077}, -0.2f, -3.9f, 18.2f},
};
constexpr FlagSpot kFlagSpots22[] = { // Kynesgrove
    {{133827, 11592, -12449}, 5.8f, 4.6f, 12.2f},
    {{135427, 12488, -12108}, 0.5f, 3.9f, 2.8f},
    {{135427, 9992, -11939}, 7.4f, 4.5f, 18.5f},
};
constexpr FlagSpot kFlagSpots23[] = { // Darkwater Crossing
    {{121786, -32920, -9846}, 3.6f, -2.4f, 1.6f},
    {{122746, -35032, -9897}, 1.4f, 2.6f, -1.4f},
    {{120570, -34264, -9812}, -4.6f, -2.6f, 9.2f},
};
constexpr FlagSpot kFlagSpots24[] = { // Dragon Bridge
    {{-101135, 81484, -12539}, -6.8f, 1.6f, 30.5f},
    {{-102095, 80780, -12534}, 1.8f, -0.0f, 1.1f},
    {{-99215, 84364, -11779}, -11.4f, 10.9f, -5.5f},
};
constexpr FlagSpot kFlagSpots25[] = { // Karthwasten
    {{-130298, 39500, -6490}, -5.8f, -10.2f, -5.7f},
    {{-132922, 38796, -6175}, -8.1f, -3.6f, 22.9f},
    {{-134906, 39244, -5852}, -3.3f, -6.5f, 7.9f},
};
constexpr FlagSpot kFlagSpots26[] = { // Ivarstead
    {{77524, -66257, 10856}, -3.3f, 1.0f, 3.5f},
    {{77620, -62465, 10925}, -0.0f, 19.0f, -52.0f},
    {{76724, -65025, 10863}, -2.1f, 5.7f, 11.9f},
};
constexpr FlagSpot kFlagSpots27[] = { // Shor's Stone
    {{164637, -58890, 6675}, 14.3f, -6.4f, 1.3f},
    {{165789, -60362, 6922}, 9.1f, 5.4f, 5.8f},
    {{162461, -60170, 7116}, 3.0f, -5.7f, 18.6f},
};
constexpr FlagSpot kFlagSpots28[] = { // Stonehills
    {{-8674, 64798, -11581}, 2.7f, 1.0f, -2.0f},
    {{-7522, 63390, -11388}, 3.0f, 0.9f, -10.5f},
    {{-5922, 64606, -11389}, 3.7f, 5.6f, -8.2f},
};
constexpr FlagSpot kFlagSpots29[] = { // the Farm on the Open Grass
    {{16120, 4920, -4340}, 2.6f, 4.8f, -12.7f},
    {{17520, 7340, -4365}, 4.2f, 5.6f, 2.2f},
    {{15440, 10720, -4443}, -0.6f, 2.3f, 6.1f},
};
constexpr FlagSpot kFlagSpots30[] = { // Anga's Mill
    {{107774, 32353, -10901}, -1.0f, -22.0f, -0.6f},
    {{111870, 32417, -11894}, 1.8f, -5.7f, 3.9f},
};
constexpr FlagSpot kFlagSpots31[] = { // Battle-Born Farm
    {{35113, -4429, -4394}, -0.6f, -6.1f, 4.8f},
    {{36393, -5965, -4492}, -1.7f, 1.6f, 4.8f},
};
constexpr FlagSpot kFlagSpots32[] = { // Brandy-Mug Farm
    {{135206, 24214, -12923}, -2.7f, 4.8f, 11.3f},
    {{139686, 26454, -12903}, 11.7f, -5.2f, -51.4f},
};
constexpr FlagSpot kFlagSpots33[] = { // Chillfurrow Farm
    {{28717, -13987, -4434}, -9.6f, -2.1f, -14.2f},
    {{29677, -12451, -4276}, -8.3f, -3.6f, 13.8f},
};
constexpr FlagSpot kFlagSpots34[] = { // Dushnikh Yal
    {{-143418, -24077, -1072}, 5.2f, -0.1f, 37.3f},
    {{-145018, -22477, -1042}, 3.7f, 2.7f, -26.8f},
    {{-143290, -21965, -1267}, 1.5f, -7.4f, 49.9f},
};
constexpr FlagSpot kFlagSpots35[] = { // Gloombound Mine
    {{157184, 6553, -5599}, -2.0f, 21.1f, -7.8f},
    {{159296, 5081, -3734}, -3.5f, 10.0f, -60.0f},
};
constexpr FlagSpot kFlagSpots36[] = { // Goldenglow Estate
    {{153755, -96015, 10748}, -0.2f, 4.5f, 22.2f},
    {{155611, -95503, 11043}, 1.7f, 3.9f, -2.6f},
};
constexpr FlagSpot kFlagSpots37[] = { // Half-Moon Mill
    {{-45746, -59017, 927}, -7.2f, -5.8f, 14.3f},
    {{-43698, -57865, 879}, -0.5f, -8.0f, -6.4f},
};
constexpr FlagSpot kFlagSpots38[] = { // Heartwood Mill
    {{130558, -95034, 10968}, -8.1f, 0.8f, -4.4f},
    {{133374, -96186, 10691}, -1.1f, -3.7f, 1.9f},
};
constexpr FlagSpot kFlagSpots39[] = { // Hlaalu Farm
    {{145725, 32417, -13455}, 11.7f, -0.9f, -32.1f},
    {{146237, 34657, -13681}, 0.4f, 1.9f, -9.3f},
};
constexpr FlagSpot kFlagSpots40[] = { // Hollyfrost Farm
    {{147459, 35675, -13645}, -0.7f, 6.4f, 21.3f},
    {{149635, 36827, -13274}, 2.8f, 6.5f, 14.0f},
};
constexpr FlagSpot kFlagSpots41[] = { // Katla's Farm
    {{-72806, 96156, -11561}, -5.7f, -10.2f, -34.5f},
    {{-74662, 96284, -11479}, 0.5f, -3.0f, -1.6f},
};
constexpr FlagSpot kFlagSpots42[] = { // Left Hand Mine
    {{-164938, 2248, -4489}, 0.6f, 3.3f, -13.4f},
    {{-165834, 8, -4465}, 5.3f, -6.2f, 48.6f},
};
constexpr FlagSpot kFlagSpots43[] = { // Loreius Farm
    {{35431, 24363, -7361}, 4.8f, -6.1f, 1.3f},
    {{32615, 24811, -6696}, 1.4f, -8.3f, 0.9f},
};
constexpr FlagSpot kFlagSpots44[] = { // Merryfair Farm
    {{166223, -86513, 11187}, -7.9f, -3.6f, -3.5f},
    {{166927, -88177, 11080}, -3.4f, -0.2f, -8.0f},
};
constexpr FlagSpot kFlagSpots45[] = { // Mixwater Mill
    {{107695, -7315, -13024}, -7.5f, -1.6f, 24.0f},
    {{107887, -5907, -13047}, -1.0f, -7.2f, 19.4f},
};
constexpr FlagSpot kFlagSpots46[] = { // Mor Khazgur
    {{-149346, 83676, -6580}, -0.1f, -3.7f, 10.5f},
    {{-151010, 82588, -6582}, -0.1f, 1.3f, 19.7f},
    {{-151650, 80540, -6456}, 11.4f, -1.1f, 28.2f},
};
constexpr FlagSpot kFlagSpots47[] = { // Narzulbur
    {{155197, 11833, -5153}, 1.6f, 21.4f, 14.9f},
    {{156797, 12793, -4613}, -2.1f, 10.6f, 28.5f},
    {{157117, 9913, -4575}, -1.6f, 10.0f, 24.8f},
};
constexpr FlagSpot kFlagSpots48[] = { // Nightgate Inn
    {{74327, 48355, -5954}, -6.2f, -3.9f, 6.2f},
    {{72791, 50147, -6271}, -0.7f, 6.9f, 23.5f},
};
constexpr FlagSpot kFlagSpots49[] = { // Old Hroldan
    {{-114833, -6785, -5298}, -7.0f, 0.7f, -6.0f},
    {{-112465, -8449, -5190}, -1.0f, -0.6f, -0.6f},
};
constexpr FlagSpot kFlagSpots50[] = { // Pelagia Farm
    {{21416, -16195, -4446}, 4.7f, 2.5f, 13.2f},
    {{18536, -17091, -4527}, 4.3f, 1.0f, 0.8f},
};
constexpr FlagSpot kFlagSpots51[] = { // Salvius Farm
    {{-165291, 3821, -4525}, -0.2f, -0.8f, 0.3f},
    {{-163947, 5293, -4511}, -0.8f, -1.9f, -11.1f},
};
constexpr FlagSpot kFlagSpots52[] = { // Sarethi Farm
    {{114389, -70735, 11442}, 1.8f, -1.3f, 8.8f},
    {{112213, -70863, 11491}, 1.4f, 2.9f, 4.7f},
};
constexpr FlagSpot kFlagSpots53[] = { // Snow-Shod Farm
    {{165005, -106198, 10891}, 0.2f, 2.6f, 29.2f},
    {{166221, -108246, 11198}, -1.1f, -2.9f, 9.6f},
};
constexpr FlagSpot kFlagSpots54[] = { // Solitude Sawmill
    {{-76227, 91705, -13637}, -16.0f, 3.9f, 4.1f},
    {{-78147, 91001, -13869}, -11.1f, -5.0f, 31.0f},
};
constexpr FlagSpot kFlagSpots55[] = { // Soljund's Sinkhole
    {{-115405, 5788, -5147}, 8.3f, 5.4f, 27.4f},
    {{-116813, 6940, -5420}, -3.3f, 8.8f, 13.8f},
};
constexpr FlagSpot kFlagSpots56[] = { // Whistling Mine
    {{127422, 74007, -7534}, 16.8f, -7.9f, -2.9f},
    {{127550, 76119, -7986}, 8.7f, -7.2f, 9.9f},
};
constexpr FlagSpot kFlagSpots57[] = { // Amol
    {{127155, 74260, -7597}, 15.2f, -7.1f, 23.4f},
    {{130467, 76724, -8764}, 1.0f, -8.3f, 43.2f},
    {{127539, 76180, -7994}, 8.7f, -8.1f, 14.7f},
};
constexpr FlagSpot kFlagSpots58[] = { // Blackmoor
    {{-21809, 851, -6680}, 1.2f, -12.6f, -7.6f},
    {{-22513, 2515, -6969}, 11.8f, 5.2f, 8.7f},
    {{-23729, 339, -6827}, 11.5f, 19.0f, 11.7f},
};
constexpr FlagSpot kFlagSpots59[] = { // Dunstad Grove
    {{-59134, 52751, -11556}, -11.4f, -13.9f, -30.8f},
    {{-58046, 50063, -12106}, -2.9f, 0.8f, 8.0f},
    {{-57470, 51919, -12015}, -4.4f, -7.6f, -17.9f},
};
constexpr FlagSpot kFlagSpots60[] = { // Nimalten
    {{85203, -45447, 7346}, -1.6f, -6.3f, 27.5f},
    {{82323, -43015, 6787}, 1.8f, 17.3f, -39.9f},
    {{82515, -44871, 7412}, 21.1f, 11.7f, -0.0f},
};
constexpr FlagSpot kFlagSpots61[] = { // North Keep
    {{-50207, -54919, 1326}, -0.4f, 1.0f, 10.5f},
    {{-49311, -55367, 1315}, 4.6f, -2.7f, 39.8f},
    {{-52511, -52487, 1249}, 0.2f, 1.9f, -5.2f},
};
constexpr FlagSpot kFlagSpots62[] = { // Granite Hall
    {{-97240, -19819, -5671}, 0.2f, 9.3f, -8.5f},
    {{-98904, -19051, -5880}, -1.9f, 9.3f, -4.9f},
    {{-95672, -19995, -5483}, 0.3f, 8.7f, 16.3f},
};
constexpr FlagSpot kFlagSpots63[] = { // Pargran
    {{109302, -5029, -13223}, 1.2f, -7.3f, -0.8f},
    {{110974, -3949, -13318}, -0.1f, 0.1f, 2.6f},
    {{113406, -2349, -13249}, -5.4f, 2.6f, 40.1f},
};
constexpr FlagSpot kFlagSpots64[] = { // Vernim Wood
    {{164671, -27732, -6228}, 16.3f, -2.5f, 26.9f},
    {{160959, -23508, -6724}, 1.3f, 4.6f, 11.0f},
    {{162495, -24468, -6560}, 9.7f, 3.4f, -24.6f},
};
constexpr FlagSpot kFlagSpots65[] = { // Hayfell
    {{-10803, 4001, -6878}, 3.1f, 1.8f, 6.3f},
    {{-11059, 6305, -7071}, 5.9f, -0.3f, 44.5f},
    {{-13555, 4129, -6984}, 3.6f, 5.6f, 4.1f},
};
constexpr FlagSpot kFlagSpots66[] = { // Windbowl
    {{-56199, -11894, -6282}, 1.0f, 0.2f, -1.0f},
    {{-54471, -12342, -6257}, 1.7f, 2.4f, 3.0f},
    {{-55175, -10806, -6302}, 1.3f, 0.3f, -0.1f},
};
constexpr FlagSpot kFlagSpots67[] = { // Lampstair
    {{-55394, 12244, -6597}, 0.5f, -4.1f, 15.8f},
    {{-57842, 13364, -6105}, 16.9f, -6.0f, 24.8f},
    {{-59378, 10420, -5550}, 4.5f, -4.2f, 11.5f},
};
constexpr FlagSpot kFlagSpots68[] = { // Reedholm
    {{-20095, -9008, -6388}, -3.7f, 0.7f, -5.8f},
    {{-22847, -10096, -6428}, 8.3f, -8.4f, -30.3f},
    {{-21183, -12336, -6243}, 3.4f, 3.9f, -0.0f},
};
constexpr FlagSpot kFlagSpots69[] = { // Harkfall
    {{-99646, 9743, -1290}, -4.3f, 6.7f, -3.8f},
    {{-98814, 8079, -797}, 22.0f, 2.7f, 25.1f},
    {{-98046, 10575, -1288}, -0.6f, -4.1f, 9.5f},
};
constexpr FlagSpot kFlagSpots70[] = { // Keelhome
    {{-12200, 113530, -13416}, 8.2f, 0.9f, 24.6f},
    {{-9256, 113402, -13338}, 6.5f, -2.3f, 1.6f},
    {{-7656, 112570, -13318}, -1.8f, -1.9f, 13.3f},
};
constexpr FlagSpot kFlagSpots71[] = { // Steamholt
    {{118456, -19149, -9980}, 9.4f, -4.7f, -12.7f},
    {{121336, -17549, -10060}, 1.6f, 3.3f, -14.8f},
    {{121400, -14477, -10106}, 1.7f, -1.9f, -10.4f},
};
constexpr FlagSpot kFlagSpots72[] = { // Askwell
    {{136981, 67682, -8378}, -6.0f, 12.5f, -34.4f},
    {{140565, 66722, -8963}, 1.8f, -5.4f, 16.3f},
    {{144389, 63346, -9784}, -3.4f, -1.2f, -11.5f},
};
constexpr FlagSpot kFlagSpots73[] = { // Emberward
    {{41513, 27513, -7942}, 3.9f, 1.7f, 3.7f},
    {{43497, 24249, -7240}, 12.7f, 9.8f, 7.2f},
    {{44857, 25737, -7232}, 5.1f, 7.2f, -11.0f},
};
constexpr FlagSpot kFlagSpots74[] = { // Emberstep
    {{207815, -111337, 7392}, -0.4f, 2.6f, 14.4f},
    {{205959, -111657, 7265}, -2.4f, 5.0f, -10.9f},
    {{204103, -111529, 7183}, -12.1f, -1.1f, -0.4f},
};
constexpr FlagSpot kFlagSpots75[] = { // Rainkeep
    {{-126396, -27992, 1527}, -1.9f, -3.4f, -8.2f},
    {{-123996, -27800, 1046}, 5.3f, 4.8f, 20.6f},
    {{-125276, -28312, 1341}, -2.8f, -17.7f, -60.0f},
};
constexpr FlagSpot kFlagSpots76[] = { // Reedhaven
    {{-52948, 79622, -13934}, -0.0f, -0.2f, -0.7f},
    {{-50772, 78982, -14014}, 4.7f, 2.8f, 32.6f},
    {{-55380, 78470, -13900}, 6.4f, 5.2f, -34.3f},
};
constexpr FlagSpot kFlagSpots77[] = { // Newhearth
    {{-332, -82228, 4983}, -5.9f, 7.2f, -12.6f},
    {{372, -80564, 5109}, 6.6f, 2.1f, -38.8f},
    {{340, -83316, 4884}, -1.7f, 1.8f, 16.0f},
};
constexpr FlagSpot kFlagSpots78[] = { // Saltrime
    {{-80961, 132002, -13575}, 4.3f, 0.9f, -5.3f},
    {{-81553, 130562, -13341}, 9.2f, 4.7f, -23.0f},
    {{-77441, 128738, -13279}, 7.7f, -4.4f, -0.6f},
};
constexpr FlagSpot kFlagSpots79[] = { // Ropehold
    {{-155586, 105604, -13191}, 5.2f, -0.2f, 12.8f},
    {{-159234, 104324, -12508}, 4.3f, 13.1f, 29.0f},
    {{-158210, 106308, -13258}, 22.0f, -2.4f, 7.0f},
};
constexpr FlagSpot kFlagSpots80[] = { // Birchwater
    {{163277, -72115, 8216}, 0.0f, 0.0f, 4.0f},
    {{156518, -74419, 9898}, 0.0f, 0.0f, 3.8f},
    {{150067, -78694, 12698}, 4.8f, 2.9f, -16.4f},
};
constexpr FlagSpot kFlagSpots81[] = { // Rainbough
    {{-57833, -69473, -1271}, -11.4f, -10.5f, 11.5f},
    {{-58857, -65377, -480}, -15.3f, -1.4f, 26.6f},
    {{-55753, -67873, -977}, -9.1f, 1.1f, -25.8f},
};
constexpr FlagSpot kFlagSpots82[] = { // Lambsrest
    {{9455, 38114, -97}, -2.8f, -10.8f, 1.9f},
    {{8303, 40290, 285}, -6.4f, -11.7f, -27.4f},
    {{8623, 42722, 554}, -4.1f, -6.5f, -27.5f},
};
constexpr FlagSpot kFlagSpots83[] = { // Ironpine
    {{-116623, 100765, -6335}, 0.1f, -2.0f, 1.1f},
    {{-115983, 97949, -6606}, -12.1f, 2.3f, -4.7f},
    {{-114255, 95389, -6892}, -1.9f, -0.7f, -1.0f},
};
constexpr FlagSpot kFlagSpots84[] = { // Openhand
    {{-76931, 40877, -11895}, 8.8f, 10.8f, 5.8f},
    {{-77763, 37933, -11450}, 11.8f, 19.8f, -11.1f},
    {{-75635, 39885, -11407}, 8.5f, 10.8f, -13.5f},
};
constexpr FlagSpot kFlagSpots85[] = { // Gullrest
    {{-62942, 132225, -11398}, 1.0f, 0.8f, 6.2f},
    {{-64798, 132097, -11191}, 0.9f, -2.0f, 0.5f},
    {{-65054, 134273, -11190}, -0.6f, -2.7f, -10.5f},
};
constexpr FlagSpot kFlagSpots86[] = { // Steedfold
    {{-101472, 112417, -5226}, 1.5f, 0.6f, 1.9f},
    {{-101856, 110881, -5179}, -0.5f, -8.8f, 7.0f},
    {{-101664, 111777, -5212}, 1.9f, 0.8f, -0.1f},
};
constexpr FlagSpot kFlagSpots87[] = { // Hearken
    {{158622, 82567, -13962}, 0.2f, -0.8f, 1.9f},
    {{157534, 84679, -13942}, -0.0f, 0.0f, -0.1f},
    {{161246, 82439, -13966}, 0.5f, 0.3f, 1.7f},
};
constexpr FlagSpot kFlagSpots88[] = { // Rimewatch
    {{161417, 63946, -13946}, 0.7f, 0.7f, -4.3f},
    {{162185, 63242, -13908}, 7.1f, 6.1f, 45.9f},
    {{162505, 65034, -13864}, -2.2f, 10.9f, -7.6f},
};
constexpr FlagSpot kFlagSpots89[] = { // Cinderstair
    {{-29944, 52734, -11724}, 9.7f, -2.0f, 30.0f},
    {{-28824, 52046, -11630}, 15.1f, -2.6f, 20.2f},
    {{-30136, 49406, -10534}, 22.0f, 0.7f, -12.6f},
};
constexpr FlagSpot kFlagSpots90[] = { // Cloudshelf
    {{-21321, -22069, -6076}, 1.8f, -4.3f, 1.9f},
    {{-25097, -21877, -6147}, 0.5f, 2.3f, 25.9f},
    {{-23753, -19893, -6278}, 4.7f, -3.1f, 10.6f},
};
constexpr FlagSpot kFlagSpots91[] = { // Lastlamp
    {{-12920, -112162, 20081}, 3.5f, -4.6f, -26.6f},
    {{-13688, -112866, 20041}, 1.7f, 5.0f, 1.1f},
    {{-13176, -111522, 20054}, 10.5f, 6.1f, -60.0f},
};
constexpr FlagSpot kFlagSpots92[] = { // Songeaves
    {{179589, -78099, 7848}, 3.0f, -0.6f, 2.9f},
    {{180165, -76819, 7759}, 5.6f, 4.3f, 12.9f},
    {{181445, -77971, 7844}, 0.5f, 0.7f, 5.1f},
};
constexpr FlagSpot kFlagSpots93[] = { // Basketfell
    {{-181332, 39832, 3025}, 4.1f, -10.0f, 4.8f},
    {{-179540, 40024, 2745}, 10.1f, -13.7f, -0.2f},
    {{-180884, 41624, 3270}, -22.0f, -11.0f, 30.9f},
};
constexpr FlagSpot kFlagSpots94[] = { // Quillrest
    {{85304, 91698, -10957}, 9.9f, 2.9f, 8.7f},
    {{84920, 89138, -10365}, 11.6f, -2.2f, -7.3f},
    {{81464, 87666, -9818}, 4.0f, -3.6f, -4.1f},
};
constexpr FlagSpot kFlagSpots95[] = { // Oakenfell
    {{-65896, -45480, -682}, -1.3f, 0.5f, 9.5f},
    {{-66536, -43112, -697}, 1.6f, -1.7f, -5.1f},
    {{-64872, -43944, -711}, 2.5f, -0.9f, 11.7f},
};
constexpr FlagSpot kFlagSpots96[] = { // Ochrehang
    {{-110524, 63677, -5684}, 5.0f, -0.0f, -42.8f},
    {{-110476, 60877, -5268}, 3.6f, -3.6f, -8.1f},
    {{-111804, 63565, -6035}, 5.7f, 15.7f, 25.4f},
};
constexpr FlagSpot kFlagSpots97[] = { // Snowbell
    {{13157, -68002, 5764}, 8.3f, 4.3f, -16.8f},
    {{16229, -68386, 6190}, -5.9f, 10.8f, 50.2f},
    {{14501, -69474, 5971}, 6.0f, 7.0f, 20.2f},
};
constexpr FlagSpot kFlagSpots98[] = { // Oakwood
    {{-15606, -63576, 604}, 3.0f, -0.7f, -22.4f},
    {{-18614, -65752, 677}, 3.9f, -1.0f, -1.1f},
    {{-17334, -68312, 956}, -3.5f, 2.7f, -6.4f},
};
constexpr FlagSpot kFlagSpots99[] = { // Aurora
    {{-27149, -67451, 856}, 4.2f, 7.8f, -5.4f},
    {{-28237, -65339, 870}, 2.0f, -4.8f, -16.4f},
    {{-31693, -66235, 920}, 0.9f, 1.1f, 2.8f},
};
constexpr FlagSpot kFlagSpots100[] = { // Reich Corigate
    {{100616, -90263, 13813}, 12.6f, -1.3f, 10.5f},
    {{99208, -90263, 13885}, 5.0f, -8.1f, -4.1f},
    {{101192, -88983, 13470}, 11.5f, -12.8f, 0.4f},
};
constexpr FlagSpot kFlagSpots101[] = { // Dunpar Wall
    {{31583, 75010, -9320}, -5.5f, 9.6f, 10.6f},
    {{33759, 72386, -9480}, 0.4f, -6.1f, 18.4f},
    {{29983, 74114, -9425}, 1.8f, -1.2f, 19.5f},
};
constexpr FlagSpot kFlagSpots102[] = { // Laintar Dale
    {{154547, 55296, -13969}, -1.3f, -1.0f, 15.3f},
    {{161587, 57472, -13959}, 0.9f, -0.8f, 12.8f},
    {{159411, 55680, -13746}, -0.1f, -0.2f, -0.1f},
};
constexpr FlagSpot kFlagSpots103[] = { // Windstad
    {{-24949, 102794, -13922}, 0.6f, 14.5f, 13.8f},
    {{-25845, 99210, -13498}, 13.0f, -0.4f, -26.7f},
    {{-28533, 99914, -13798}, 8.7f, -1.4f, 18.7f},
};
constexpr FlagSpot kFlagSpots104[] = { // Lillemyr
    {{-32614, 95335, -13873}, -0.0f, 0.0f, 0.0f},
    {{-30790, 96295, -14011}, -5.4f, -2.1f, 4.1f},
    {{-33702, 95911, -13840}, -0.0f, 0.0f, 0.0f},
};
constexpr FlagSpot kFlagSpots114[] = { // Bromjunaar
    {{-15012, 38902, -6665}, 0.0f, 0.0f, 0.0f},
    {{-17516, 43691, -8202}, 0.0f, 0.0f, 0.0f},
    {{-14462, 42667, -7051}, 0.0f, 0.0f, 0.0f},
};
constexpr FlagSpot kFlagSpots115[] = { // Valdnhold
    {{110823, 86987, -5420}, 0.0f, 0.0f, 0.0f},
    {{109570, 87259, -5514}, 0.0f, 0.0f, 0.0f},
    {{110052, 86183, -5100}, 0.0f, 0.0f, 0.0f},
};
constexpr FlagSpot kFlagSpots116[] = { // Stonecrest
    {{1720, -52372, 1478}, 0.0f, 0.0f, 0.0f},
    {{-1126, -53682, 1480}, 0.0f, 0.0f, 0.0f},
    {{151, -53770, 1475}, 0.0f, 0.0f, 0.0f},
};
constexpr FlagSpot kFlagSpots117[] = { // Granite Hill
    {{-51394, -33355, -3741}, 0.0f, 0.0f, 0.0f},
    {{-54447, -33391, -3627}, 0.0f, 0.0f, 0.0f},
    {{-56694, -31662, -3642}, 0.0f, 0.0f, 0.0f},
};
std::span<const FlagSpot> FlagSpotsOf(size_t aPlace) noexcept
{
    switch (aPlace)
    {
    case 0: return kFlagSpots0;
    case 1: return kFlagSpots1;
    case 2: return kFlagSpots2;
    case 3: return kFlagSpots3;
    case 4: return kFlagSpots4;
    case 5: return kFlagSpots5;
    case 6: return kFlagSpots6;
    case 7: return kFlagSpots7;
    case 8: return kFlagSpots8;
    case 20: return kFlagSpots20;
    case 21: return kFlagSpots21;
    case 22: return kFlagSpots22;
    case 23: return kFlagSpots23;
    case 24: return kFlagSpots24;
    case 25: return kFlagSpots25;
    case 26: return kFlagSpots26;
    case 27: return kFlagSpots27;
    case 28: return kFlagSpots28;
    case 29: return kFlagSpots29;
    case 30: return kFlagSpots30;
    case 31: return kFlagSpots31;
    case 32: return kFlagSpots32;
    case 33: return kFlagSpots33;
    case 34: return kFlagSpots34;
    case 35: return kFlagSpots35;
    case 36: return kFlagSpots36;
    case 37: return kFlagSpots37;
    case 38: return kFlagSpots38;
    case 39: return kFlagSpots39;
    case 40: return kFlagSpots40;
    case 41: return kFlagSpots41;
    case 42: return kFlagSpots42;
    case 43: return kFlagSpots43;
    case 44: return kFlagSpots44;
    case 45: return kFlagSpots45;
    case 46: return kFlagSpots46;
    case 47: return kFlagSpots47;
    case 48: return kFlagSpots48;
    case 49: return kFlagSpots49;
    case 50: return kFlagSpots50;
    case 51: return kFlagSpots51;
    case 52: return kFlagSpots52;
    case 53: return kFlagSpots53;
    case 54: return kFlagSpots54;
    case 55: return kFlagSpots55;
    case 56: return kFlagSpots56;
    case 57: return kFlagSpots57;
    case 58: return kFlagSpots58;
    case 59: return kFlagSpots59;
    case 60: return kFlagSpots60;
    case 61: return kFlagSpots61;
    case 62: return kFlagSpots62;
    case 63: return kFlagSpots63;
    case 64: return kFlagSpots64;
    case 65: return kFlagSpots65;
    case 66: return kFlagSpots66;
    case 67: return kFlagSpots67;
    case 68: return kFlagSpots68;
    case 69: return kFlagSpots69;
    case 70: return kFlagSpots70;
    case 71: return kFlagSpots71;
    case 72: return kFlagSpots72;
    case 73: return kFlagSpots73;
    case 74: return kFlagSpots74;
    case 75: return kFlagSpots75;
    case 76: return kFlagSpots76;
    case 77: return kFlagSpots77;
    case 78: return kFlagSpots78;
    case 79: return kFlagSpots79;
    case 80: return kFlagSpots80;
    case 81: return kFlagSpots81;
    case 82: return kFlagSpots82;
    case 83: return kFlagSpots83;
    case 84: return kFlagSpots84;
    case 85: return kFlagSpots85;
    case 86: return kFlagSpots86;
    case 87: return kFlagSpots87;
    case 88: return kFlagSpots88;
    case 89: return kFlagSpots89;
    case 90: return kFlagSpots90;
    case 91: return kFlagSpots91;
    case 92: return kFlagSpots92;
    case 93: return kFlagSpots93;
    case 94: return kFlagSpots94;
    case 95: return kFlagSpots95;
    case 96: return kFlagSpots96;
    case 97: return kFlagSpots97;
    case 98: return kFlagSpots98;
    case 99: return kFlagSpots99;
    case 100: return kFlagSpots100;
    case 101: return kFlagSpots101;
    case 102: return kFlagSpots102;
    case 103: return kFlagSpots103;
    case 104: return kFlagSpots104;
    case 114: return kFlagSpots114;
    case 115: return kFlagSpots115;
    case 116: return kFlagSpots116;
    case 117: return kFlagSpots117;
    default: return {};
    }
}
