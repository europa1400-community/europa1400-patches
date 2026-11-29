/* Reviewed call-site names and edit hashes only; no original game bytes. */
static const struct { const char *symbol; uint32_t hash; int three_args; } g_sites[] = {
    {"mf_creature_death", 0x3e5116eau, 0},
    {"mf_employee_death_1", 0x191eb1feu, 0},
    {"mf_alchemist_death", 0x46e76a21u, 1},
    {"mf_employee_death_2", 0x62e560f3u, 0},
    {"mf_accident_creature_death", 0x023a55b3u, 0},
    {"mf_accident_death", 0x2e232845u, 0},
    {"mf_serious_injury", 0x52be877bu, 0},
    {"mf_creature_injury", 0xc5fba75du, 0},
    {"mf_worker_injury", 0xfb11531cu, 0},
    {"mf_scripted_death", 0x2ed49302u, 0},
};
