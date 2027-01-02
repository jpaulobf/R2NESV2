#pragma once

#include <map>
#include <string>

// Nomes de referência, sem decidir suporte. Quem decide é o carregador do core.
// https://www.nesdev.org/wiki/List_of_mappers
inline const char *mapperName(int id)
{
    static const std::map<int, const char *> names{
        {0, "NROM"}, {1, "MMC1"}, {2, "UxROM"}, {3, "CNROM"}, {4, "MMC3 / MMC6"}, {5, "MMC5"}, {6, "FFE F4xxx"}, {7, "AxROM"}, {8, "FFE F3xxx"}, {9, "MMC2"}, {10, "MMC4"}, {11, "Color Dreams"}, {12, "SL-5020B"}, {13, "CPROM"}, {15, "100-in-1"}, {16, "Bandai FCG"}, {17, "FFE F8xxx"}, {18, "Jaleco SS88006"}, {19, "Namco 163"}, {21, "Konami VRC4a/c"}, {22, "Konami VRC2a"}, {23, "Konami VRC2b / VRC4e/f"}, {24, "Konami VRC6a"}, {25, "Konami VRC2c / VRC4b/d"}, {26, "Konami VRC6b"}, {27, "World Hero VRC4"}, {28, "Action 53"}, {30, "UNROM 512"}, {31, "NSF"}, {32, "Irem G-101"}, {33, "Taito TC0190"}, {34, "BNROM / NINA-001"}, {40, "SMB2j"}, {47, "MMC3 multicart"}, {51, "11-in-1"}, {52, "MMC3 multicart"}, {58, "X-in-1"}, {64, "Tengen RAMBO-1"}, {65, "Irem H3001"}, {66, "GxROM"}, {67, "Sunsoft-3"}, {68, "Sunsoft-4"}, {69, "Sunsoft FME-7 / 5B"}, {70, "Bandai 74161"}, {71, "Camerica BF909x"}, {72, "Jaleco JF-17"}, {73, "Konami VRC3"}, {75, "Konami VRC1"}, {76, "Namco 3446"}, {77, "Irem LROG017"}, {78, "Irem / Jaleco"}, {79, "NINA-03/06 / Sachen SA-016-1M"}, {80, "Taito X1-005"}, {82, "Taito X1-017"}, {83, "Cony"}, {85, "Konami VRC7"}, {87, "Jaleco JF-xx"}, {88, "Namco 118"}, {90, "J.Y. Company"}, {91, "HK-SF3"}, {93, "Sunsoft-2"}, {94, "UN1ROM"}, {95, "Namco 3425"}, {97, "Irem TAM-S1"}, {99, "Nintendo VS. System"}, {105, "NES-EVENT"}, {107, "Magic Series"}, {113, "HES NTD-8"}, {114, "MMC3 / Super Game"}, {115, "Kasheng SFC-02B"}, {118, "TxSROM (MMC3)"}, {119, "TQROM (MMC3)"}, {123, "H2288"}, {132, "TXC 22211"}, {133, "Sachen SA-72008"}, {137, "Sachen 8259D"}, {138, "Sachen 8259B"}, {139, "Sachen 8259C"}, {141, "Sachen 8259A"}, {143, "Sachen SA-NROM"}, {144, "AGCI-50282"}, {145, "Sachen SA-72007"}, {147, "Sachen TC-U01-1.5M"}, {148, "Sachen SA-0037"}, {149, "Sachen SA-0036"}, {150, "Sachen 74LS374N"}, {151, "VS. VRC1"}, {152, "Bandai 74161"}, {153, "Bandai LZ93D50"}, {154, "Namco 3453"}, {155, "MMC1A"}, {159, "Bandai 24C01"}, {163, "Nanjing"}, {164, "PEC-9588 / CY2000-3"}, {165, "Waixing MMC3"}, {166, "Subor"}, {167, "Subor"}, {168, "Racermate Challenge II"}, {180, "UNROM (Crazy Climber)"}, {182, "Super Game (114)"}, {183, "Shui Guan Pipe"}, {184, "Sunsoft-1"}, {185, "CNROM com proteção"}, {187, "MMC3 (187)"}, {189, "Street Fighter II / MMC3"}, {193, "Fighting Hero"}, {202, "150-in-1"}, {206, "DxROM / Namco 118"}, {209, "J.Y. Company"}, {210, "Namco 175 / 340"}, {211, "J.Y. Company"}, {212, "Multicart 212"}, {215, "Sugar Softec 8237"}, {216, "Bonza / Magic Jewelry II"}, {228, "Action 52"}, {232, "Camerica Quattro"}, {243, "Sachen SA-020A"}, {244, "C&E"}, {250, "Nitra MMC3"}, {262, "SHERO"}, {263, "KOF97"}, {521, "Dreamtech01"}};
    const auto it = names.find(id);
    return it == names.end() ? "nome não catalogado" : it->second;
}

// Equivalência informativa para placas UNIF rejeitadas. A presença do mapper
// iNES correspondente não implica que o carregador aceite a placa UNIF.
// https://www.nesdev.org/wiki/UNIF_to_NES_2.0_Mapping
inline int unifMapper(const std::string &board)
{
    static const std::map<std::string, int> equivalents{
        {"NROM-128", 0}, {"NROM-256", 0}, {"TLROM", 4}, {"H2288", 123}, {"22211", 132}, {"SA-72008", 133}, {"SACHEN-8259D", 137}, {"SACHEN-8259B", 138}, {"SACHEN-8259C", 139}, {"SACHEN-8259A", 141}, {"SA-NROM", 143}, {"SA-72007", 145}, {"SA-0037", 148}, {"SA-0036", 149}, {"8237", 215}, {"SHERO", 262}, {"KOF97", 263}, {"DREAMTECH01", 521}};
    const auto it = equivalents.find(board);
    return it == equivalents.end() ? -1 : it->second;
}