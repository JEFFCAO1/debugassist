# include <common.h>
# include <config.h>
# include <command.h>
# include <flash.h>
# include <i2c.h>
# include "cmd_fmh.h"
# include <oem/ami/fmh/fmh.h>
# include "cmd.h"
#include <flash.h>
#include <mtd/cfi_flash.h>
#include <spi_flash.h>
#include <environment.h>
#include <console.h>
#include "soc_hw.h"


#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_SUPPORT 
# include "hrot_ifc.h"
#endif

#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
# include <mmc.h>
# include <fat.h>
# include <net.h>
extern int Firmware_AutoRecovery(u8 force_recovery, u8 imgheadererr);
#endif

#ifdef CONFIG_YAFU_RECOVER_MULTIPLE_SPI_SUPPORT
int recover_both_spi=0;
#endif

#ifdef CONFIG_SPX_FEATURE_PLATGUARD_SUPPORT
extern void CheckAndRecoverPrimarySPI(void);
#endif


# define  KERNEL_LOADADDR	0xC00000
# define  KERNEL_FILE		"/boot/kernel_fit"
# define  KERNEL_DTB		"/boot/kernel.dtb"
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT
# define UIMAGE_LOADADDR	(ASPEED_DRAM_BASE + 0x1000000  )
# define DTB_LOADADDR		(ASPEED_DRAM_BASE + 0x8000 )
# define INITRD_LOADADDR	(ASPEED_DRAM_BASE + 0x2000000 )
# define SECURE_KEY_LOADADDR	(ASPEED_SRAM_BASE + 0xec00 ) 
# define SECURE_IV_LOADADDR		(ASPEED_SRAM_BASE + 0xee00 ) 
#endif

# define AUTO_HIGH_VER_FW          	0x0
# define IMAGE_1                   	0x1
# define IMAGE_2                   	0x2
# define AUTO_LOW_VER_FW           	0x3
# define MOST_RECENTLY_PROG_FW     	0x4
# define LEAST_RECENTLY_PROG_FW    	0x5

#define IMG1_index_val  0
#define IMG2_index_val  1

#define HEXA 'H'
#define DECI 'D'

typedef struct
{
    u8 major_ver;
    u8 minor_ver;
#if (FMH_MAJOR==1 && FMH_MINOR==6)
    u8 aux_ver[2];
#elif (FMH_MAJOR==1 && FMH_MINOR>=7)
    u8 aux_ver[6];
#endif
}VersionInfo;

#ifdef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
        #define CE1_ADDRESS_SEGMENT 0x28000000 
	struct spi_flash *flashspi=NULL;
#endif
#ifdef CONFIG_SPX_FEATURE_SINGLE_SPI_ABR
	#define CE0_START_ADDRESS 0x20000000
#endif
#if defined(CONFIG_SPX_FEATURE_HW_FAILSAFE_BOOT) && defined(CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
extern unsigned char broken_spi_banks; // specify the number of broken SPI flash bank
#endif

#ifdef CONFIG_BOOTLOGO_SUPPORT
extern int ShowBootLogoByAddress(unsigned int logo_bin_addr, int idx);
#endif

extern int do_protect (cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[]);
extern int Get_bootargs(char *bootargs,int rootisinitrd,int RootMtdNo, int mmc);

/* Note: Currently FMH support is done only for the first bank */
//extern flash_info_t flash_info[CONFIG_SYS_MAX_FLASH_BANKS];

int check_firmware_recovery(void);

#ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
#define WDT_ENABLE                      0x01
#define WDT_TIMEOUT                     0xF4240     // 1 second
#define WDT_TRIGGER                     0x00004755  // Trigger Passcode
#define WDT_CLOCK                       0x10        // 1MHz Clock for WDT
#define WDT_RESET_SYSTEM                0x02        // Enable System-Reset-On-Timeout
#define WDT_CLR_EVT_COUNTER             0x76        // Clear the Timeout Counter & Boot Source code
#define WDT2_SECOND_BOOT_CODE           0xEA0000    // Enable Second Boot Code upon reset
#define WDT_CUR_BOOTSRC_MASK            0x10
#define FMC_WDT2_REG            	 AST_FMC_BASE+0x64
#endif

#if defined(CONFIG_SPX_FEATURE_FAIL_SAFE_BOOTING) || defined(CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY)
extern int Enable_watchdog(unsigned long *wdt_timeout_status);
extern int Disable_watchdog(void);
#endif

#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
extern int fwupdate(void);
#endif

#ifdef CONFIG_R2C_SUPPORT
extern int rconsole(void);
#else
int  
UpdateFirmware(void)
{
#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
	env_set("mode", "1"); 
	fwupdate();
#endif
return 0;
}
int
do_fwupdate(cmd_tbl_t *cmdtp, int flag , int argc, char * const argv[])
{
	return UpdateFirmware();
}

U_BOOT_CMD(
	fwupdate,	1,	1,	do_fwupdate,
	"Start Firmware Recovery Update",
	""
);

#endif

unsigned long g_wdt_reset_status = 0 ;


int __ReadJumperConfig(void)
{
	return -1;
}
int ReadJumperConfig(void) 
	__attribute__((weak, alias("__ReadJumperConfig")));

/* U-boot's cmd function to list FMH */
int
do_fmh (cmd_tbl_t *cmdtp, int flag , int argc, char * const argv[])
{
	return ListFMH();
}

U_BOOT_CMD(
	fmh,	1,	1,	do_fmh,
	"List the Flash Module Headers",
	""
);

/* U-boot's cmd function to boot using FMH  Has one argument with
 * the values from 0 to 2.  It is  either  0 (OS), 1 (DIAG), 2 (RECOVERY)
 */
int
do_bootfmh(cmd_tbl_t *cmdtp, int flag, int argc, char * const argv[])
{
	short PathID;

	if (argc == 1)
	{
		/* Get the BootPath ID from the Hardware configuration Jumper */
		PathID = ReadJumperConfig();

		/* If Read Jumper Config not supported, boot to OS */
		if (PathID == -1)
			PathID = 0;
	}
	else
	{
		/* Get the BootPath ID from the Argument */
		PathID = (unsigned short)simple_strtoul(argv[1],NULL,0);
	}

	if (PathID > 4)
	{
		printf("Usage : bootfmh <Arg> . Arg = 0 to 4\n");
		return 1;
	}

	return BootFMH((unsigned short)1 << PathID);
}

U_BOOT_CMD(bootfmh,	2,	0,	do_bootfmh,
	"Boot using FMH Modules",
	"<Arg>  (Arg = 0 to 2)"
);

int EnableSocflash (unsigned short InterfaceID)
{
	int reg = 0;
	
	*(volatile u32 *)(0x1e6e2000) = 0x1688A8A8;
	if (InterfaceID == 0)
		*(volatile u32 *)(0x1e6e2000 + 0x180) |= 0x2;
	else if (InterfaceID == 1)
	{
		*(volatile u32 *)(0x1e789000 + 0x80) |= 0x100;
		*(volatile u32 *)(0x1e789000 + 0x100) &= ~(0x40);
		*(volatile u32 *)(0x1e6e2000 + 0x7C) = (0x100000);
	}
	//*(volatile u32 *)(0x1e6e2000) = 0;
	
	reg = *(volatile u32 *)(0x1E6E2000 + 0x180);
	if (reg & 0x2)
		printf("soc flash mode via pcie is enable\n");
	reg = *(volatile u32 *)(0x1E6E2000 + 0x70);
	if (!(reg & 0x100000))
		printf("soc flash mode via lpc is enable\n");
	return 0;
}

int 
do_bootmenu (cmd_tbl_t *cmdtp, int flag , int argc, char * const argv[]) 
{ 
	unsigned short PathID = 2;
	unsigned short InterfaceID = 0; 
	 
	while (PathID >= 2) 
	{ 
		printf("------ Boot Options-------\n"); 
		printf("\t0. Normal Boot\n");
		printf("\t1. socflash Recovery\n");
		printf("Select Boot Option:\n"); 
		PathID = getc() - '0'; 
		if (PathID == 1)
		{
			printf("\t0. socflash via pcie\n"); 
			printf("\t1. socflash via lpc\n"); 
			printf("Select Interface Option:\n"); 
			InterfaceID = getc() - '0'; 
		}
	} 
	if (PathID == 1)
		return EnableSocflash(InterfaceID);
	else
		return BootFMH((unsigned short)1 << PathID); 
} 

U_BOOT_CMD(bootmenu,	1,	1,	do_bootmenu, 
	"Show Boot Path menu", 
	"" 
); 
 
 
/* Actual function implementing FMH Listing*/
/* Returns 0 on success, else 1 on failure */
int
ListFMH(void)
{
    //unsigned char buf[64*1024] = {0};
#ifdef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
    char gb_flash_banks[MAX_FLASH_SIZE];
    memset(gb_flash_banks,0,sizeof(gb_flash_banks));
    int gb_flash_banks_long = 0;
    if(get_flash_macro("global-flash-banks",gb_flash_banks) == 0)
    {
            gb_flash_banks_long = simple_strtoull(gb_flash_banks, NULL, MAX_FLASH_SIZE);
    }
    else
    {
           printf(" read fail from get_flash_macro \n"); 
	   return -ENODEV;
    }
	struct spi_flash *flash=NULL;
        flash = kzalloc(gb_flash_banks_long * sizeof(struct spi_flash), GFP_KERNEL);
        if (!flash){
                printk("flash alloc fail \n");
                return -ENOMEM;
        }

#else
    struct spi_flash *flash=NULL;
#endif

    unsigned long flashsize=0,SectorCount=0;
    unsigned long SectorSize=0;
    int i=0;
    int j=0;
    int k=0;
    int ret=0;
    u8 Aux_Format = 0;
    int aux_ver_length = 0;
    FMH	*fmh;
    unsigned char Name[9] = {0};
    unsigned char Aux_Version_HEX[16] = {0};
    unsigned long Aux_Version_DECI = 0;
    char *aux_tmp = NULL;
    MODULE_INFO *mod;
    long SkipSize;

#ifdef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
    int cs=0;
    for(cs=0; cs < gb_flash_banks_long ; cs++)
    {
        flash[cs] = *spi_flash_probe(CONFIG_ENV_SPI_BUS, cs,
                            CONFIG_ENV_SPI_MAX_HZ, CONFIG_ENV_SPI_MODE);
	/* the comparison will  always evaluated as `false` for the pointer operand */
	//if (flash[cs] != NULL)
       	//{
        //	printf("\nspi_flash_probe failed on cs = %d\n",cs);
        //    	continue;
       	//}

	flashsize = flash[cs].size;
        SectorSize = 0x10000; //flash->erase_size;//0x10000;//flash->sector_size;
        SectorCount = flashsize/SectorSize;
        printf("chip %d Flash size 0x%lx Sector size 0x%lx SectorCount 0x%lx\n",cs,flashsize,SectorSize,SectorCount);

        for(i=0;i<SectorCount;)
        {
            #if 0
            fmh = ScanforFMH((unsigned char *)(CONFIG_SYS_FLASH_BASE+(i*SectorSize)),SectorSize);
            if (fmh == NULL)
            {
                i++;
                continue;
            }
            #endif

	    fmh = ScanforFMH(&flash[cs],((i*SectorSize)),SectorSize); 
            if (fmh == NULL)
            {
                i++;
                continue;
            }
	    /* Print Information about the FMH and its module */
            printf("\nFMH Located at 0x%08lx of Size 0x%08x\n",
                    (unsigned long)((i*SectorSize)),le32_to_host(fmh->FMH_AllocatedSize));

            mod = &(fmh->Module_Info);
            strncpy((char *)Name,(char *)mod->Module_Name,8);
            Name[8]=0;
	    
	    Aux_Format = 0;	
	    aux_ver_length = (int)strlen((char *)mod->Module_Ver_Aux);
	
	    if((mod->Module_Ver_Aux[aux_ver_length - 1]) == 0xee || (mod->Module_Ver_Aux[aux_ver_length - 1]) == 0xdd)
	    {
		Aux_Format = ((mod->Module_Ver_Aux[aux_ver_length - 1]) == 0xee)? HEXA : DECI ;
		
		for (k = 0, j = 0; (k < aux_ver_length - 1) && (j <  (sizeof(Aux_Version_HEX) - 1)) ; k++, j += 2)
        	{
          		ret = snprintf((char*)Aux_Version_HEX + j, sizeof(Aux_Version_HEX), "%02x", mod->Module_Ver_Aux[k]);
			if(ret < 0)
				printf("Error in Aux Version conversion\n");
        	}
	       	Aux_Version_HEX[j] = '\0';
		
		if(Aux_Format == DECI)
		{
			Aux_Version_DECI = strtoul((char *)Aux_Version_HEX, &aux_tmp, 16);
	        }
	    }
        
	    printf("Name    : %s\n",Name);

            if( FMH_MAJOR==1 && FMH_MINOR>=7 )
                (Aux_Format == HEXA) ? printf("Ver     : %d.%02d.0x%s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,Aux_Version_HEX): (Aux_Format == DECI) ? printf("Ver     : %d.%02d.%lu\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,Aux_Version_DECI):printf("Ver     : %d.%02d.%s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,mod->Module_Ver_Aux);
            else if( FMH_MAJOR==1 && FMH_MINOR==6 )
                printf("Ver     : %d.%02d.%.2s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,mod->Module_Ver_Aux);
            else
                printf("Ver     : %d.%02d\n",mod->Module_Ver_Major,mod->Module_Ver_Minor);
            
            printf("Type    : 0x%04x\n",le16_to_host(mod->Module_Type));
            printf("Flags   : 0x%04x\n",le16_to_host(mod->Module_Flags));
            printf("Size    : 0x%08x\n",le32_to_host(mod->Module_Size));

            if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
                printf("Location: 0x%08x\n", le32_to_host(mod->Module_Location));
            else
                printf("Location: 0x%08lx\n",((i*SectorSize)) + le32_to_host(mod->Module_Location));

            printf("LoadAddr: 0x%08x\n",le32_to_host(mod->Module_Load_Address));
            printf("--------------------------------------------------\n");
	    
	               if (i*SectorSize > le32_to_host(mod->Module_Location)) /* Special case of AltFMH (FMH location > Module_Location */
                SkipSize=SectorSize;
            else
                /* Skip the Sectors occupied by the Module */
                SkipSize = le32_to_host(fmh->FMH_AllocatedSize);

            while ((SkipSize > 0) && (i < SectorCount))
            {
                SkipSize-=SectorSize;
                i++;
            }

        } /* sector */
    }
#else	   

    flash = spi_flash_probe(CONFIG_ENV_SPI_BUS, CONFIG_ENV_SPI_CS,
                        CONFIG_ENV_SPI_MAX_HZ, CONFIG_ENV_SPI_MODE);
    if (flash == NULL) 
    {
        puts("\nspi_flash_probe failed");
        hang();
    }

    flashsize = flash->size;
    //flashsize = CONFIG_SPX_FEATURE_GLOBAL_USED_FLASH_SIZE;
    SectorSize = 0x10000; //flash->erase_size;//0x10000;//flash->sector_size;
    SectorCount = flashsize/SectorSize;
   printf("Flash size 0x%lx Sector size 0x%lx SectorCount 0x%lx\n",flashsize,SectorSize,SectorCount);

    for(i=0;i<SectorCount;)
    {
                   #if 0
        fmh = ScanforFMH((unsigned char *)(CONFIG_SYS_FLASH_BASE+(i*SectorSize)),SectorSize);
        if (fmh == NULL)
        {
            i++;
            continue;
        }
        #endif

        fmh = ScanforFMH(flash,((i*SectorSize)),SectorSize);
        if (fmh == NULL)
        {
            i++;
            continue;
        }


        /* Print Information about the FMH and its module */
        printf("\nFMH Located at 0x%08lx of Size 0x%08x\n",
                (unsigned long)((i*SectorSize)),le32_to_host(fmh->FMH_AllocatedSize));

        mod = &(fmh->Module_Info);
        strncpy((char *)Name,(char *)mod->Module_Name,8);
        Name[8]=0;

	Aux_Format = 0;	
	aux_ver_length = (int)strlen((char *)mod->Module_Ver_Aux);
	
	if((mod->Module_Ver_Aux[aux_ver_length - 1]) == 0xee || (mod->Module_Ver_Aux[aux_ver_length - 1]) == 0xdd)
	{
		Aux_Format = ((mod->Module_Ver_Aux[aux_ver_length - 1]) == 0xee)? HEXA : DECI ;
		
		for (k = 0, j = 0; (k < aux_ver_length - 1) && (j <  (sizeof(Aux_Version_HEX) - 1)) ; k++, j += 2)
        	{
          		ret = snprintf((char*)Aux_Version_HEX + j, sizeof(Aux_Version_HEX), "%02x", mod->Module_Ver_Aux[k]);
			if(ret < 0)
				printf("Error in Aux Version conversion\n");
        	}
	       	Aux_Version_HEX[j] = '\0';
		
		if(Aux_Format == DECI)
		{
			Aux_Version_DECI = strtoul((char *)Aux_Version_HEX, &aux_tmp, 16);
		}
	}
        
	printf("Name    : %s\n",Name);
        
        if( FMH_MAJOR==1 && FMH_MINOR>=7 )
	{
            (Aux_Format == HEXA) ? printf("Ver     : %d.%02d.0x%s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,Aux_Version_HEX): (Aux_Format == DECI) ? printf("Ver     : %d.%02d.%lu\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,Aux_Version_DECI):printf("Ver     : %d.%02d.%s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,mod->Module_Ver_Aux);
	}
        else if( FMH_MAJOR==1 && FMH_MINOR==6 )
            printf("Ver     : %d.%02d.%.2s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,mod->Module_Ver_Aux);
        else
            printf("Ver     : %d.%02d\n",mod->Module_Ver_Major,mod->Module_Ver_Minor);

        printf("Type    : 0x%04x\n",le16_to_host(mod->Module_Type));
        printf("Flags   : 0x%04x\n",le16_to_host(mod->Module_Flags));
        printf("Size    : 0x%08x\n",le32_to_host(mod->Module_Size));

        if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
            printf("Location: 0x%08x\n", le32_to_host(mod->Module_Location));
        else
            printf("Location: 0x%08lx\n",((i*SectorSize)) + le32_to_host(mod->Module_Location));

        printf("LoadAddr: 0x%08x\n",le32_to_host(mod->Module_Load_Address));
        printf("--------------------------------------------------\n");


        if (i*SectorSize > le32_to_host(mod->Module_Location)) /* Special case of AltFMH (FMH location > Module_Location */
            SkipSize=SectorSize;
        else
            /* Skip the Sectors occupied by the Module */
            SkipSize = le32_to_host(fmh->FMH_AllocatedSize);

        while ((SkipSize > 0) && (i < SectorCount))
        {
            SkipSize-=SectorSize;
            i++;
        }
    
    } /* sector */


#if 0
    if(0)
    {
        flash_read(0,64*1024,buf);
        printf("Buffer %x %x %x %x \n",buf[0],buf[1],buf[2],buf[3]);
    }
#endif
#if 0
	flash_info_t *flinfo;
	unsigned long SectorSize=CONFIG_SPX_FEATURE_GLOBAL_ERASE_BLOCK_SIZE;
	unsigned long SectorCount=0,flashsize=0;
	long SkipSize;
	int i,bank;
	FMH	*fmh;
	MODULE_INFO *mod;
	unsigned char Name[9];

	printf("Listing FMH Modules\n");

	for (bank=0;bank<CONFIG_SYS_MAX_FLASH_BANKS;bank++)
	{
		flinfo = &flash_info[bank];
		flashsize += flinfo->size;		
		if (flinfo->size == 0)
			break;
	}
	SectorCount = flashsize/SectorSize;
	for (i=0;i<SectorCount;)
	{	
#if 0
            #ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
            if( (i*SectorSize) >= (2 * CONFIG_SPX_FEATURE_GLOBAL_USED_FLASH_SIZE) ) { break; }
            #else
            if( (i*SectorSize) >= CONFIG_SPX_FEATURE_GLOBAL_USED_FLASH_SIZE ) { break; }
            #endif
#endif
			fmh = ScanforFMH((unsigned char *)(CONFIG_SYS_FLASH_BASE+(i*SectorSize)),SectorSize);
			if (fmh == NULL)
			{
				i++;
				continue;
			}

			/* Print Information about the FMH and its module */
			printf("\nFMH Located at 0x%08lx of Size 0x%08x\n",
					(unsigned long)(CONFIG_SYS_FLASH_BASE+(i*SectorSize)),le32_to_host(fmh->FMH_AllocatedSize));

			mod = &(fmh->Module_Info);
			strncpy((char *)Name,(char *)mod->Module_Name,8);
			Name[8]=0;
			printf("Name    : %s\n",Name);
			
			if( FMH_MAJOR==1 && FMH_MINOR>=7 )
				printf("Ver     : %d.%02d.%.6s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,mod->Module_Ver_Aux);
			else if( FMH_MAJOR==1 && FMH_MINOR==6 )
				printf("Ver     : %d.%02d.%.2s\n",mod->Module_Ver_Major,mod->Module_Ver_Minor,mod->Module_Ver_Aux);
			else
				printf("Ver     : %d.%02d\n",mod->Module_Ver_Major,mod->Module_Ver_Minor);

			printf("Type 	: 0x%04x\n",le16_to_host(mod->Module_Type));
			printf("Flags	: 0x%04x\n",le16_to_host(mod->Module_Flags));
			printf("Size 	: 0x%08x\n",le32_to_host(mod->Module_Size));

			if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
				printf("Location: 0x%08x\n", CONFIG_SYS_FLASH_BASE + le32_to_host(mod->Module_Location));
			else
				printf("Location: 0x%08lx\n",(CONFIG_SYS_FLASH_BASE+(i*SectorSize)) + le32_to_host(mod->Module_Location));

			printf("LoadAddr: 0x%08x\n",le32_to_host(mod->Module_Load_Address));

			/* Validate CheckSum */
			if (le16_to_host(mod->Module_Flags) & MODULE_FLAG_VALID_CHECKSUM)
			{
				UINT32 ChkSum;
				if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
					ChkSum=  CalculateCRC32((unsigned char *)CONFIG_SYS_FLASH_BASE+
								le32_to_host(mod->Module_Location),
								le32_to_host(mod->Module_Size));
				else
					ChkSum  = CalculateCRC32((unsigned char *)(CONFIG_SYS_FLASH_BASE+(i*SectorSize))+
								le32_to_host(mod->Module_Location),
								le32_to_host(mod->Module_Size));
				if (ChkSum == le32_to_host(mod->Module_Checksum))
					printf("CheckSum: Valid\n");
				else
					printf("CheckSum: Invalid\n");
			}
			else
					printf("CheckSum: Not Computed\n");



			printf("--------------------------------------------------\n");


			if (i*SectorSize > le32_to_host(mod->Module_Location)) /* Special case of AltFMH (FMH location > Module_Location */
				SkipSize=SectorSize;
			else
				/* Skip the Sectors occupied by the Module */
				SkipSize = le32_to_host(fmh->FMH_AllocatedSize);

			while ((SkipSize > 0) && (i < SectorCount))
			{
				SkipSize-=SectorSize;
				i++;
			}
			
		} /* sector */
#endif
#endif
	return 0;
}

int
GetFMHSectorLocationSize(char * Name, unsigned long * Location, unsigned long * Size)
{
	//flash_info_t *flinfo;
                struct spi_flash *flash;
        unsigned long SectorSize=0;
        unsigned long SectorCount=0,flashsize=0;
        long SkipSize;
        int i;
        FMH     *fmh;
        MODULE_INFO *mod;
	unsigned long gb_used_flash_size_long=0;
	char gb_used_flash_size[MAX_FLASH_SIZE];
	char erase_blaock_size[MAX_FLASH_SIZE];
	memset(gb_used_flash_size,0,sizeof(gb_used_flash_size));
        memset(erase_blaock_size,0,sizeof(erase_blaock_size));

	if(0)
        {
                gb_used_flash_size_long=gb_used_flash_size_long;
        }

        if ((NULL == Name) || (NULL == Location) || (NULL == Size))
        {
                printf ("Invalid pointers to get FMH information\n");
                return -1;
        }

	/* for (bank=0;bank<CONFIG_SYS_MAX_FLASH_BANKS;bank++)
        {
                flinfo = &flash_info[bank];
                flashsize += flinfo->size;
                if (flinfo->size == 0)
                        break;
        }*/
        flash = spi_flash_probe(CONFIG_ENV_SPI_BUS, CONFIG_ENV_SPI_CS,
                        CONFIG_ENV_SPI_MAX_HZ, CONFIG_ENV_SPI_MODE);
    	if (flash == NULL)
    	{
        	puts("\nspi_flash_probe failed");
        	hang();
    	}
	if(get_flash_macro("global-erase-block-size",erase_blaock_size) == 0)
        {
                SectorSize=simple_strtoull(erase_blaock_size, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
		return -ENODEV;
        }
	if(get_flash_macro("global-used-flash-size",gb_used_flash_size) == 0)
        {
                gb_used_flash_size_long = simple_strtoull(gb_used_flash_size, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
		return -ENODEV;
        }
	flashsize = flash->size;
                SectorSize = 0x10000;
        SectorCount = flashsize/SectorSize;
        for (i=0;i<SectorCount;)
        {
                #ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
		#ifndef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
                if( (i*SectorSize) >= (2 * gb_used_flash_size_long) ) { break; }
		#endif
                #else
                if( (i*SectorSize) >= gb_used_flash_size_long ) { break; }
                #endif

                //fmh = ScanforFMH((unsigned char *)(CONFIG_SYS_FLASH_BASE+(i*SectorSize)),SectorSize);
                                fmh = ScanforFMH(flash,(i*SectorSize),SectorSize);
                if (fmh == NULL)
                {
                        i++;
                        continue;
                }
		mod = &(fmh->Module_Info);
                if (0 == strncmp((char *)Name,(char *)mod->Module_Name,8))
                {
                        *Size = le32_to_host(mod->Module_Size);
                                                if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
                                *Location = le32_to_host(mod->Module_Location);
                                                else
                                *Location = (i*SectorSize) + le32_to_host(mod->Module_Location);
                        break;
                }

                                if (i*SectorSize > le32_to_host(mod->Module_Location)) /* Special case of AltFMH (FMH location > Module_Location */
                                        SkipSize=SectorSize;
                                else
                                        /* Skip the Sectors occupied by the Module */
                                        SkipSize = le32_to_host(fmh->FMH_AllocatedSize);
		while ((SkipSize > 0) && (i < SectorCount))
                {
                        SkipSize-=SectorSize;
                        i++;
                }

        } /* sector */

        return (i >= SectorCount) ? -1 : 0;
}

/****************************************************************************/
//extern int gDefaultEnvironment;


/**
*@fn ValidateBootImage
*@brief checks the boot image according to boot option.
*@param imagetoboot[in]  -  boot option, firmware image versions.
*@param imagetoboot[out] -  boot image.
**/
u8 ValidateBootImage(u8 bootopt,  VersionInfo fwimgver[])
{
    u8 bootimg = 0;
    VersionInfo *fwinfo1 = NULL;
    VersionInfo *fwinfo2 = NULL;
	
    if(bootopt == AUTO_HIGH_VER_FW)
    {
	    fwinfo1 = &fwimgver[IMG1_index_val];
	    fwinfo2 = &fwimgver[IMG2_index_val];
    }
    if(bootopt == AUTO_LOW_VER_FW)
    {
	    fwinfo1 = &fwimgver[IMG2_index_val];
	    fwinfo2 = &fwimgver[IMG1_index_val];
    }

    if ( fwinfo1->major_ver > fwinfo2->major_ver )
        bootimg = IMAGE_1;
    else if ( fwinfo1->major_ver < fwinfo2->major_ver )
        bootimg = IMAGE_2;
    else if ( fwinfo1->minor_ver > fwinfo2->minor_ver )
        bootimg = IMAGE_1;
    else if ( fwinfo1->minor_ver < fwinfo2->minor_ver )
        bootimg = IMAGE_2;
    else
    {
	if( FMH_MAJOR==1 && FMH_MINOR>=6 ) // AUX available with FMH version 1.6 and above
	{
	    if(strncmp((char *)fwinfo1->aux_ver,(char *)fwinfo2->aux_ver,sizeof(fwinfo1->aux_ver)) > 0)
	        bootimg = IMAGE_1;
	    else if(strncmp((char *)fwinfo1->aux_ver,(char *)fwinfo2->aux_ver,sizeof(fwinfo1->aux_ver)) < 0)
	        bootimg = IMAGE_2;
	    else
            	bootimg = 0;
	}
    }

return bootimg;
}


/**
*@fn ReadEnvVarAndGetBootOption
*@brief Reads the Env variable bootselector, based on the value set it env variable, the image to be booted is assigned
*@param imagetoboot[in] - the image to be booted (image1 or image2).
*@param failsafeboot[in] - is it fail safe boot.
*@param firmware_ver[in] - firmware info versions.
*@param [out]  0 - on success
*             -1 - on error
**/
int  ReadEnvVarAndGetBootOption(u8 *imagetoboot,u8 failsafeboot,  VersionInfo  firmware_ver[], VersionInfo  platform_ver[])
{
      char *selector = NULL;
      char *update   = NULL;
      u8 boot_opt, recent_img, boot_img;

      selector = env_get("bootselector");
      if (selector == NULL) {
           printf("uboot env variable bootselector not present \n");
           return -1;
      }
      boot_opt = *selector - 48;

      update = env_get("recentlyprogfw");
      if (update == NULL) {
          printf(" uboot env variable recentlyprogfw not present");
          return -1;
      }
      recent_img = *update - 48;


      switch(boot_opt)
      {
	case IMAGE_1:
		*imagetoboot = IMAGE_1;
	        break;
	case IMAGE_2:
		*imagetoboot = IMAGE_2;
		break;
	case AUTO_HIGH_VER_FW:
                if( (boot_img = ValidateBootImage(AUTO_HIGH_VER_FW, firmware_ver) ))
                {
                    *imagetoboot = boot_img;
                }// ValidateBootImage will return zero if both firmware image versions matches, then need to check platform versions
                else if( (boot_img = ValidateBootImage(AUTO_HIGH_VER_FW, platform_ver) ) )
                {
                    *imagetoboot = boot_img;
                }// ValidateBootImage will return zero if both platform versions matches, then booting image1 as defautly.
                else
                {
                    *imagetoboot = IMAGE_1;
                }
                break;
	case AUTO_LOW_VER_FW:
                if( (boot_img = ValidateBootImage(AUTO_LOW_VER_FW, firmware_ver) ))
                {
                    *imagetoboot = boot_img;
                }// ValidateBootImage will return zero if both firmware image versions  matches, then need to check platform versions
                else if( (boot_img = ValidateBootImage(AUTO_LOW_VER_FW, platform_ver) ))
                {
                    *imagetoboot = boot_img;
                }// ValidateBootImage will return zero if both platform versions matches, then booting image1 as defautly.
                else
                {
                    *imagetoboot = IMAGE_1;
                }
                break;
	case MOST_RECENTLY_PROG_FW:
		if ( recent_img == IMAGE_1 )
			*imagetoboot = IMAGE_1;
		else
			*imagetoboot = IMAGE_2;

		break;
	case  LEAST_RECENTLY_PROG_FW:
                recent_img = *update - 48;
		if ( recent_img == IMAGE_1 )
			*imagetoboot = IMAGE_2;
		else
			*imagetoboot = IMAGE_1;
		break;
	default:
	      printf("Invalid boot option \n");
              return -1;
	      break;
      }
#ifndef CONFIG_SPX_FEATURE_SINGLE_SPI_ABR
      if(failsafeboot)
      {
	 if(*imagetoboot == IMAGE_1)
	 {
		env_set("fwimage1corrupted","yes");
		env_set("bootselector","2");
		env_save();
		*imagetoboot = IMAGE_2;
	 }
	 else if(*imagetoboot == IMAGE_2)
	 {
		env_set("fwimage2corrupted","yes");
		env_set("bootselector","1");
		env_save();
		*imagetoboot = IMAGE_1;
	 }
         else
       	 {
             printf("Invalid Boot option...\n");
             return -1;
         }
#ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
	 *((volatile unsigned long *)(WDT2_CLR_TIMEOUT_STAT_REG)) = WDT_CLR_EVT_COUNTER;
#endif
      }
#endif

return 0;
}


/*
 *@fn    : check_firmware_recovery
 *@breif : moves firmware to recovery mode if both images are corrupted
 */
int check_firmware_recovery()
{
	if( env_get("fwimage1corrupted") && env_get("fwimage2corrupted") )
	{
		printf("Both Images corrupted so moving Remote Recovery Mode...\n");
		#ifdef CONFIG_YAFU_RECOVER_MULTIPLE_SPI_SUPPORT
			if(CONFIG_YAFU_RECOVER_MULTIPLE_SPI_SUPPORT==1)
			{
        	        	printf("recovering both spi\n");
	                	recover_both_spi=1;
			}
	        #endif
		/*Need to disable watchdog reset before firmware Recovery */
		#ifdef CONFIG_SPX_FEATURE_FAIL_SAFE_BOOTING
			Disable_watchdog();
		#endif
        #ifdef CONFIG_R2C_SUPPORT
	        return rconsole();      /* Remote Recovery Mode */
	    #else
	        UpdateFirmware();
		    return -1;
	    #endif
	}
	return 0;
}


/**
*@fn GetBootImage
*@brief provides image to boot. 
*@param imagetoboot[in] - the image to be booted (image1 or image2).
*@param [out]  0 - on success
*             -1 - on error
**/


int GetBootImage(u8 *imagetoboot)
{

//	flash_info_t *flinfo;
	unsigned long i=0,SectorSize=0;
	unsigned long SectorCount=0,flashsize=0;
	unsigned long watchdog_reset_status = 0;
	u8 imgIndex=0,img1_presence=0,img2_presence=0;
	FMH	*fmh = NULL;
	MODULE_INFO *mod = NULL;
	struct spi_flash *flash;
	int gb_flash_banks_long = 0;
	unsigned long gb_used_flash_size_long = 0;
	char erase_blaock_size[MAX_FLASH_SIZE];
        char gb_flash_banks[MAX_FLASH_SIZE];
	char gb_used_flash_size[MAX_FLASH_SIZE];
        memset(gb_used_flash_size,0,sizeof(gb_used_flash_size));
        memset(erase_blaock_size,0,sizeof(erase_blaock_size));
        memset(gb_flash_banks,0,sizeof(gb_flash_banks));
	if(0)
        {
                gb_used_flash_size_long=gb_used_flash_size_long;
        }
	if(0)
        {
                gb_flash_banks_long=gb_flash_banks_long;
        }
        if(get_flash_macro("global-erase-block-size",erase_blaock_size) == 0)
        {
                SectorSize=simple_strtoull(erase_blaock_size, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
		return -ENODEV;
        }

        if(get_flash_macro("global-flash-banks",gb_flash_banks) == 0)
        {
                gb_flash_banks_long = simple_strtoull(gb_flash_banks, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
		return -ENODEV;
        }
        if(get_flash_macro("global-used-flash-size",gb_used_flash_size) == 0)
        {
                gb_used_flash_size_long = simple_strtoull(gb_used_flash_size, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
		return -ENODEV;
        }

#ifdef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
        VersionInfo firmware_ver[gb_flash_banks_long], platform_ver[gb_flash_banks_long];
#else
        VersionInfo firmware_ver[2], platform_ver[2];
#endif
#ifdef CONFIG_SPX_FEATURE_FAIL_SAFE_BOOTING
#ifdef CONFIG_SPX_FEATURE_SW_FAILSAFE_BOOT
    Enable_watchdog(&watchdog_reset_status);
#else
    *imagetoboot=Enable_watchdog(&watchdog_reset_status);
    #ifdef CONFIG_SPX_FEATURE_SINGLE_SPI_ABR
    	return 0;
    #endif
#endif
#endif

#if defined CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
        int cs=0;
        flashspi = kzalloc(gb_flash_banks_long * sizeof(struct spi_flash), GFP_KERNEL);
        if (!flashspi){
                printk("flashspi alloc fail \n");
                return -ENOMEM;
        }

    for(cs=0; cs<gb_flash_banks_long ; cs++)
    {
        flashspi[cs]= *spi_flash_probe(CONFIG_ENV_SPI_BUS, cs,
                      CONFIG_ENV_SPI_MAX_HZ, CONFIG_ENV_SPI_MODE);
	/* the comparison will always evaluated as `false` for the pointer operand */
        //if (&flashspi[cs] == 0)
        //{
        //    printf("\nspi_flash_probe failed for cS=%d\n",cs);
        //    continue;
        //}
#if defined (CONFIG_SPX_FEATURE_HW_FAILSAFE_BOOT)  && defined(CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
        /* Boot from first bank when alternative boot occurs
        * therefore determine bank 1 is broken or not.
        */
        if (cs == 1)
            broken_spi_banks = 2;
#endif
    }


    #ifndef CONFIG_SPX_FEATURE_SW_FAILSAFE_BOOT
    return 0;
    #endif


#endif
        flash = spi_flash_probe(CONFIG_ENV_SPI_BUS, CONFIG_ENV_SPI_CS,
					CONFIG_ENV_SPI_MAX_HZ, CONFIG_ENV_SPI_MODE);
	if(flash == NULL)
	{
		puts("\nspi_flash_probe failed");
		hang();
	}


	flashsize = 2*(flash->size);
	SectorCount = flashsize/SectorSize;
        memset(&platform_ver,0,sizeof(platform_ver));
 
        #if defined (CONFIG_SPX_FEATURE_SW_FAILSAFE_BOOT)  && defined(CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
        for(cs=0; cs< gb_flash_banks_long ; cs++)
	{	
	       if (cs>0)
	       {
	         imgIndex++;
	       }
        #endif
		/* Scan through the flash for FMH */
		for (i=0;i<SectorCount;)
		{
			#ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
			#ifndef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
				if( (i*SectorSize) >= (2 * gb_used_flash_size_long) ) { break; }
				if( ((i*SectorSize) >= gb_used_flash_size_long) && (imgIndex == 0) ) {
					imgIndex++; 
				}
				
			#endif
			#else
				if( (i*SectorSize) >= gb_used_flash_size_long ) { break; }
			#endif
			/* Check if FMH found at this sector */
                        #ifdef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
			printf(" ####### Before ScanforFMH(&flashspi[cs], \n");
			fmh = ScanforFMH(&flashspi[cs],(i*SectorSize),SectorSize);
                        #else
			fmh = ScanforFMH(flash,(i*SectorSize),SectorSize);
                        #endif
			if (fmh == NULL)
			{
				i++;
				continue;
			}

			/* Extract Module information and module name */
			mod = &(fmh->Module_Info);
						
			/* if firmware contains platform module need to consider*/
			if( (mod->Module_Type) == MODULE_JFFS2)
			{
				if( strncmp((char *)mod->Module_Name,"platform",8)==0 )
				{
					platform_ver[imgIndex].major_ver = mod->Module_Ver_Major;
					platform_ver[imgIndex].minor_ver = mod->Module_Ver_Minor;
					if( FMH_MAJOR == 1 && FMH_MINOR == 6 )
		        		{			
						strncpy((char *)platform_ver[imgIndex].aux_ver,(char *)mod->Module_Ver_Aux, 2);
					}					
					else if(FMH_MAJOR == 1 && FMH_MINOR >= 7)
					{
						strncpy((char *)platform_ver[imgIndex].aux_ver,(char *)mod->Module_Ver_Aux,sizeof(mod->Module_Ver_Aux));
					}
				}
			}

	
			if( (mod->Module_Type) == MODULE_FMH_FIRMWARE)
			{
				firmware_ver[imgIndex].major_ver = mod->Module_Ver_Major;
				firmware_ver[imgIndex].minor_ver = mod->Module_Ver_Minor;
				if( FMH_MAJOR == 1 && FMH_MINOR == 6 )
		                {
					strncpy((char *)firmware_ver[imgIndex].aux_ver,(char *)mod->Module_Ver_Aux, 2);
				}
				else if(FMH_MAJOR == 1 && FMH_MINOR >= 7)
				{
					strncpy((char *)firmware_ver[imgIndex].aux_ver,(char *)mod->Module_Ver_Aux,sizeof(mod->Module_Ver_Aux));
				}                   
				if( imgIndex == IMG1_index_val)
					img1_presence = 1;
				if( imgIndex == IMG2_index_val)
					img2_presence = 1;
		        }
			i++;
		}
        #if defined (CONFIG_SPX_FEATURE_SW_FAILSAFE_BOOT)  && defined(CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
	}
        #endif
		
        
        /* check whether reboot caused by watchdog modules reset */
		if(watchdog_reset_status)
		{
			// Check uboot env variable bootselector and get boot option for failsafeboot 
			if( ReadEnvVarAndGetBootOption(imagetoboot,1,firmware_ver, platform_ver) != 0)
				return -1;
        
		     if(check_firmware_recovery() !=0 )
			 {
					 return -1;
			 }
		}
		else
		{
			 if(check_firmware_recovery() !=0 )
			 {
					 return -1;
			 }
			 if( !img1_presence && img2_presence)
			 {
       			     // if any of the firmware image corrupted or not flashed, going to boot valid firmware image 
	        	     *imagetoboot = IMAGE_2;
			 }
			 else if( !img2_presence && img1_presence)
			 {
	        	     // if any of the firmware image corrupted or not flashed, going to boot valid firmware image
        		     *imagetoboot = IMAGE_1;
			 }
			 else if( img2_presence && img1_presence)
			 {
	        	     // Check uboot env variable bootselector and get boot option
			     if( ReadEnvVarAndGetBootOption(imagetoboot,0,firmware_ver, platform_ver) != 0)
	                     return -1; 
			 }
			 else
			 {
				printf("Both Images corrupted/Not Flashed so moving to Remote Recovery Mode...\n");
                                #ifdef CONFIG_SPX_FEATURE_FAIL_SAFE_BOOTING
                                    Disable_watchdog();
                                #endif
		                /*Need to disable watchdog reset before firmware Recovery */
				#ifdef CONFIG_R2C_SUPPORT
					return rconsole();      /* Remote Recovery Mode */
				#else
					UpdateFirmware();
					return -1;
				#endif
		 	 }
		}

return 0;
}

#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
void BMCAutoRecovery (void)
{
    char *pStr=NULL, *gsEnv=NULL;
    char value[2] = {0};
    u8 force_recovery = 0, imgheadererr = 0, bootretry = CONFIG_SPX_FEATURE_BMC_FIRMWARE_REBOOT_RETRY_COUNT, currentbootretry = 0;
    unsigned long wdt2TimeoutStatus = 0;

    /*Check whether force recovery image boot is triggered.*/
    pStr= env_get("forcerecovery");
    if ((pStr!= NULL ) && (strcmp(pStr,"yes") == 0))
    {
        force_recovery = 1;
    }

    pStr = NULL;
    pStr = env_get("imgheadererr");
    if ((pStr != NULL ) && (strcmp(pStr,"yes") == 0))
    {
        imgheadererr = 1;
    }

    pStr = NULL;
    pStr = env_get("bootretry");
    if (pStr != NULL )
    {
        bootretry = (int)simple_strtoul(pStr,NULL,0);
    }

    pStr = NULL;
    pStr = env_get("currentbootretry");
    if (pStr != NULL )
    {
        currentbootretry = (int)simple_strtoul(pStr,NULL,0);
    }


    wdt2TimeoutStatus = *((volatile unsigned long *)(WDT2_TIMEOUT_STAT_REG));
    *((volatile unsigned long *)(WDT2_CLR_TIMEOUT_STAT_REG)) = 0x76; //WDT_CLR_EVT_COUNTER;
    // Increment the currentbootretry, if reboot happens on watchdog.
    if(wdt2TimeoutStatus)
    {
		currentbootretry++;
    	sprintf(value,"%d",currentbootretry);
		env_set("currentbootretry",(char *)value);
		env_save();
		wdt2TimeoutStatus = 0;
    }

    if(force_recovery || imgheadererr || (currentbootretry > bootretry) )
    {
	    if (currentbootretry > bootretry)
	    {
	    	force_recovery = 1; //Exceeded the retry count. Setting the flag to enter into the recovery
	    }
        if ( Firmware_AutoRecovery(force_recovery, imgheadererr) != 0 )
        {
            if(force_recovery == 1)
            {
                env_set("forcerecovery",NULL);
                env_save();
            }

            /*Disable the watchdog as both method was failed*/
            Disable_watchdog();

            /*Reset the lastrecoveryboot*/
            env_set("lastrecoveryboot",NULL);
            env_set("recoveryinprog",NULL);
            env_save();
            /*Wait On KCS for Fimware update when Auto-Recovery failed */ 
            UpdateFirmware();
            return;
        }
    }
    else
    {
        Enable_watchdog(&g_wdt_reset_status);
	
	gsEnv = env_get("goldenside");
        if (g_wdt_reset_status & 0x00000002)
        {
            env_set("goldenside", "1");
        }
        else
        {
            env_set("goldenside", "0");
        }

	if(gsEnv != env_get("goldenside"))
	{
        	env_save();
	}

    }

}
#endif

#ifdef  CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
static int TriggerWDT2(void)
{
       /*Check for WDT2 enable, if enabled it means that panic occurs before boot complete*/
       if(!(*((volatile unsigned long *)(WDT2_CONTROL_REG)) & WDT_ENABLE ))
       {
           return -1;
       }

 	/* Disable the Watchdog Timer */
       *((volatile unsigned long *)(WDT2_CONTROL_REG)) &= ~(WDT_RESET_SYSTEM | WDT_ENABLE);

       /* Set the Timeout value to reboot immediately */
       *((volatile unsigned long *)(WDT2_RELOAD_REG)) = WDT_TIMEOUT;

       /* Set the Trigger value to restart Timer freshly */
       *((volatile unsigned long *)(WDT2_CNT_RESTART_REG)) = WDT_TRIGGER;

       /* Set the Watchdog clock to 1MHz clock */
       *((volatile unsigned long *)(WDT2_CONTROL_REG)) |= (WDT_CLOCK);

       /* Reading the Watchdog Timeout event counter*/
       {
           *((volatile unsigned long *)(WDT2_CLR_TIMEOUT_STAT_REG)) = 0x00000001;
       }
#ifdef CONFIG_SPX_FEATURE_HW_FAILSAFE_BOOT
       /* Enabling FMC WDT upon reset */
       *((volatile unsigned long *)(0x1E620000 + 0x68)) = 0xe0;//22 sec WDT time out
       *((volatile unsigned long *)(0x1E620000 + 0x6c)) = 0x4755;//reload timer value
       *((volatile unsigned long *)(FMC_WDT2_REG)) |= (0x1);//enable FMC WDT
#else
       *((volatile unsigned long *)(FMC_WDT2_REG)) = 0xEA;//disable FMC WDT
#endif       
       /* Enable back the Watchdog timer to start the Watchdog */
       /* Also set the Flag to reset the CPU on Timeout */
       *((volatile unsigned long *)(WDT2_CONTROL_REG)) |= (WDT_RESET_SYSTEM | WDT_ENABLE);
       return 0;
}
#endif

int
BootFMH(unsigned short PathID)
{
#if 1
	char Command[128] = "bootm";
	char AddrStr[128] = "0xFFFFFFFF";
	char dtbname[128]={0};

#if defined (CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
        char gb_flash_banks[MAX_FLASH_SIZE];
        memset(gb_flash_banks,0,sizeof(gb_flash_banks));
        int gb_flash_banks_long = 0;
        if(get_flash_macro("global-flash-banks",gb_flash_banks) == 0)
        {
                gb_flash_banks_long = simple_strtoull(gb_flash_banks, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
                return -ENODEV;
        }
        flashspi = kzalloc(gb_flash_banks_long * sizeof(struct spi_flash), GFP_KERNEL);
        if (!flashspi){
                printk("flashspi alloc fail \n");
                return -ENOMEM;
        }
#endif
#if defined(CONFIG_SPX_FEATURE_MMC_BOOT) || defined(CONFIG_SPX_FEATURE_HW_EMMC_BOOT)  
	//char AddrStr2[128] = "0xFFFFFFFF";
#endif
	char bootargs[256] = {0};
	char imagebooted[16] = {0};
    char goldenside[16];
	char INITRDAddrStr[128] = "0xFFFFFFFF";
	char dtsaddrstr[128] = "0xFFFFFFFF";
	memset(dtbname,'\0',128);
	if((Get_DTB_From_Soc_ID(dtbname) > 0) && (Get_DTB_From_Soc_ID(dtbname) < 128))
	{
		env_set("dtbsource",dtbname);
	}
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT	
	char lenStr[128] = "0xFFFFFFFF";
	char INITRDLenStr[128] = "0xFFFFFFFF";
	char aesCMD[5][128] = {"aes.256","dec","0xFFFFFFFF","0xFFFFFFFF","0xFFFFFFFF"};
#endif		
	char baudrate_str[16] = {0};
	char FSName[16] = {0};  /* Hope no filesystem name is bigger then 15 char long */
	u8 imagetoboot = IMAGE_1; /* By default will boot image-1 */
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT		
	char *argv[7];
#else
	char *argv[6];	
#endif	
	char *s = NULL;
	//flash_info_t *flinfo = NULL;
#ifndef CONFIG_SPX_FEATURE_HW_EMMC_BOOT
	FMH	*fmh = NULL;
	unsigned char mod_Name[9]={0};
	MODULE_INFO *mod = NULL;
	unsigned long i=0,SectorSize=0;//,flashsize=0;
	unsigned long SectorCount,StartingSector =0, startaddress;	
	long SkipSize;
	unsigned short Compression;
	int MtdPartition = 1;		/* mtdblock0 is used for full flash */
	int ret = 0;
	char erase_blaock_size[MAX_FLASH_SIZE];
        memset(erase_blaock_size,0,sizeof(erase_blaock_size));
        if(get_flash_macro("global-erase-block-size",erase_blaock_size) == 0)
        {
                SectorSize=simple_strtoull(erase_blaock_size, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
                return -ENODEV;
        }
#endif
	unsigned long initrd_address = 0xFFFFFFFF;
	unsigned long ExecuteAddr = 0xFFFFFFFF;
	unsigned long dtsaddr = 0xFFFFFFFF;
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT		
	unsigned long initrdlen = 0xFFFFFFFF;
	unsigned long len = 0xFFFFFFFF;
#endif	
	unsigned short ExecuteType = MODULE_BOOTLOADER;
	int retval = -1;
	int  silent = 0;
	int RootMtdNo = 0;
	int rootisinitrd = 0; /*indicates root is actually an initrd*/
	char *side = NULL;
	u8 golden_side;
	struct spi_flash *flash;
#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
	int  boot_fwupd = 0;
#endif
#ifdef CONFIG_BOOTLOGO_SUPPORT
	char bootlogo_addr[20] = {0};
#endif

#if defined (CONFIG_CMD_EXT4) && defined (CONFIG_CMD_MMC) && (defined (CONFIG_SPX_FEATURE_MMC_BOOT)|| defined (CONFIG_SPX_FEATURE_HW_EMMC_BOOT))
	char bootpart[256] = {0};
	int str_pos =0;
	int devicenumber =0;
	char partition[128] = {0};
#if CONFIG_SD_BOOT_SELECTOR 
	char *bootselect = NULL;
#endif
#endif
#if defined CONFIG_SPX_FEATURE_SECURE_BOOT_SUPPORT && ( defined CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK )
       int image = 0; // variable to store the image to be used for boot
#endif
	unsigned long gb_used_flash_size_ln=0;
	if(0)
	{
		gb_used_flash_size_ln=gb_used_flash_size_ln;
	}
	char gb_used_flash_size[MAX_FLASH_SIZE];
        memset(gb_used_flash_size,0,sizeof(gb_used_flash_size));
        if(get_flash_macro("global-used-flash-size",gb_used_flash_size) == 0)
        {
                gb_used_flash_size_ln=simple_strtoull(gb_used_flash_size, NULL, MAX_FLASH_SIZE);
        }
        else
        {
                printf(" read fail from get_flash_macro \n");
		return -ENODEV;
        }

	sprintf(baudrate_str,"%d",CONFIG_BAUDRATE);

#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
	s = env_get("boot_fwupd");
	if (s != NULL)
	{
		boot_fwupd = (int)simple_strtoul(s,NULL,0);
		printf("boot_fwupd is %d\n",boot_fwupd);
	}

	/* Check the variable to find out if we need to go into fwupdate mode or not */
	if(boot_fwupd)
	{
		/* If variable is set, then clear it and call fwupdate() */
		env_set("mode", "1");   
		env_save();
		fwupdate();
	}
#endif
#if 0
	if (gDefaultEnvironment == 1)
	{
		gDefaultEnvironment = 0;
		env_save ();
	}
#endif
	/* silentboot = 0 (Verbose) 2 (Progress bar) 1 (Quiet) */
	s = env_get("silent");
	if (s != NULL)
		silent = (int)simple_strtoul(s,NULL,0);

	if (PathID == 0x04)
	{
		#ifdef CONFIG_R2C_SUPPORT
			return rconsole();      /* Remote Recovery Mode */
		#else
			return UpdateFirmware();
		#endif
	}
	if (PathID == 0x08)
	{
		return 0;			/* Management Console (Restricted Version of Uboot) */
	}
	if (PathID == 0x10)
	{
		return 0;			/* Full Access to Uboot Console */
	}
#ifndef CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
	flash = spi_flash_probe(CONFIG_ENV_SPI_BUS, CONFIG_ENV_SPI_CS,
                        CONFIG_ENV_SPI_MAX_HZ, CONFIG_ENV_SPI_MODE);
    	if (flash == NULL)
    	{
        	puts("\nspi_flash_probe failed");
        	hang();
    	}
#endif

#ifdef CONFIG_SPX_FEATURE_PLATGUARD_SUPPORT
CheckAndRecoverPrimarySPI();
#endif

#ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
    if( GetBootImage(&imagetoboot) != 0 )
	 return -1;
#endif

#ifdef CONFIG_SPX_FEATURE_BMC_FIRMWARE_AUTO_RECOVERY
        BMCAutoRecovery();
#endif

#ifndef  CONFIG_SPX_FEATURE_HW_EMMC_BOOT
	printf("Image to be booted is %d\n",imagetoboot);

    if(imagetoboot == IMAGE_1)
    {
#if defined (CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
        flash = &flashspi[0]; 
        SectorCount = (gb_used_flash_size_ln/SectorSize);
        StartingSector = 0;
        startaddress=0;
#elif defined (CONFIG_SPX_FEATURE_SINGLE_SPI_ABR)
	SectorCount = ((flash->size/2)/SectorSize);
	StartingSector = 0;
	startaddress=0;
#else
        SectorCount = (gb_used_flash_size_ln/SectorSize);
        StartingSector = 0;
        startaddress=0;
#endif

    }
    else//for image2
    {
#if defined (CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
	flash = &flashspi[1]; 
	StartingSector = flash->size;
	SectorCount=StartingSector+flash->size;
	startaddress=CE1_ADDRESS_SEGMENT;
	StartingSector/=SectorSize;
	SectorCount/=SectorSize;
#elif defined(CONFIG_SPX_FEATURE_SINGLE_SPI_ABR)
	StartingSector = ((flash->size/2)/SectorSize);
	SectorCount = (flash->size/SectorSize);
	startaddress=CE0_START_ADDRESS+(flash->size/2);
#else

        StartingSector = (gb_used_flash_size_ln/SectorSize);
        SectorCount = ( (2*gb_used_flash_size_ln)/SectorSize );
        //startaddress=CONFIG_SYS_FLASH_BASE+CONFIG_SPX_FEATURE_GLOBAL_USED_FLASH_SIZE;
        startaddress=gb_used_flash_size_ln;
#endif
    }

        #ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_SUPPORT
                hrot_start();
        #endif

	/* Scan through the flash for FMH */
	for (i=StartingSector;i<SectorCount;)
	{
		/* Check if FMH found at this sector */
		fmh = ScanforFMH(flash,((i*SectorSize)),SectorSize);
		//fmh = ScanforFMH((unsigned char *)(CONFIG_SYS_FLASH_BASE+(i*SectorSize)),SectorSize);
		if (fmh == NULL)
		{
			i++;
			continue;
		}

		/* Extract Module information and module name */
		mod = &(fmh->Module_Info);
	
	#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_SUPPORT
		#if defined CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK
                /* In case of dedicated SPI, SPI need to be selected based on image to boot
                 * so passing image to boot also to hrot_update() incase of dedicated SPI */
                image = imagetoboot;
                retval = hrot_update(mod->Module_Type, mod->Module_Name, le32_to_host(mod->Module_Location), le32_to_host(fmh->FMH_AllocatedSize), le32_to_host(fmh->FMH_Location), startaddress, image);
		#else
                retval = hrot_update(mod->Module_Type, mod->Module_Name, le32_to_host(mod->Module_Location), le32_to_host(fmh->FMH_AllocatedSize), le32_to_host(fmh->FMH_Location), startaddress);
		#endif
                if(retval){
		#ifdef CONFIG_SPX_FEATURE_FAIL_SAFE_BOOTING
			while(true)
                        {
			    udelay(10000);
                        }
		#else
                        return retval;
		#endif
                }
        #endif
	
		/*To avoid junk prints if module name length is equals to size */
		strncpy((char *)mod_Name,(char *)mod->Module_Name,sizeof(mod->Module_Name));
		mod_Name[sizeof(mod->Module_Name)]=0;

#ifdef CONFIG_BOOTLOGO_SUPPORT
		if ((le16_to_host(mod->Module_Type) == MODULE_BOOTLOGO))
		{
			//showLogo
			if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8)){
				spi_flash_read(flash,(startaddress + le32_to_host(mod->Module_Location)),
						le32_to_host(mod->Module_Size),
						(char *)le32_to_host(mod->Module_Load_Address));
			} else {
				spi_flash_read(flash,((i*SectorSize) + le32_to_host(mod->Module_Location)),
						le32_to_host(mod->Module_Size),
						(char *)le32_to_host(mod->Module_Load_Address));
			}
			#if 0 // disable show logo when booting.
			ShowBootLogoByAddress( le32_to_host(mod->Module_Load_Address), 0);
			#endif 
			sprintf(bootlogo_addr," bootlogo=%x", le32_to_host(mod->Module_Location));
		}
#endif

		/* Check if Path ID Matches */
		if (!(le16_to_host(mod->Module_Flags) & PathID))
		{
			goto Skip;
			continue;
		}

		if ((le16_to_host(mod->Module_Type) == MODULE_JFFS2) ||
			(le16_to_host(mod->Module_Type) == MODULE_JFFS) ||
			(le16_to_host(mod->Module_Type) == MODULE_CRAMFS) ||
			(le16_to_host(mod->Module_Type) == MODULE_SQUASHFS) ||
			(le16_to_host(mod->Module_Type) == MODULE_INITRD_CRAMFS) ||
			(le16_to_host(mod->Module_Type) == MODULE_INITRD_SQUASHFS))
		{
			if (strncasecmp((char *)mod->Module_Name,"ROOT",8) == 0)
			{
				if(le16_to_host(mod->Module_Type) == MODULE_INITRD_CRAMFS)
				{
					rootisinitrd = 1; //found root and it is initrd
				}
				if(le16_to_host(mod->Module_Type) == MODULE_INITRD_SQUASHFS)
				{
					rootisinitrd = 1; //found root and it is initrd
				}
				RootMtdNo = MtdPartition;
				if(rootisinitrd == 0)
				{
					printf("Found Root File System @ /dev/mtdblock%d\n",RootMtdNo);
				}
				else
				{				
					if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8)){
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT		
						if ( initrd_address == 0xFFFFFFFF){
							initrdlen = le32_to_host(mod->Module_Size);
							initrd_address = startaddress + le32_to_host(mod->Module_Location);
							printf("Found INITRD Image for Root File System @ /dev/mtdblock%d flash address %lx\n",RootMtdNo,initrd_address);								
						}
#else
						initrd_address = startaddress + le32_to_host(mod->Module_Location);						
						printf("Found INITRD Image for Root File System @ /dev/mtdblock%d flash address %lx\n",RootMtdNo,initrd_address);								
#endif						
					}

				}

 				switch (le16_to_host(mod->Module_Type))
        		{
         			case MODULE_JFFS:
               			printf("Root File System is JFFS\n");
                		strncpy(FSName,"jffs",15);
                		break;
            		case MODULE_JFFS2:
               			printf("Root File System is JFFS2\n");
           			    strncpy(FSName,"jffs2",15);
              			break;
           			case MODULE_CRAMFS:
         			case MODULE_INITRD_CRAMFS:
               			printf("Root File System is CRAMFS\n");
                		strncpy(FSName,"cramfs",15);
                		break;
            		case MODULE_SQUASHFS:
         			case MODULE_INITRD_SQUASHFS:
                		printf("Root File System is SQUASHFS\n");
                		strncpy(FSName,"squashfs",15);
                		break;
            		default:
                		strncpy(FSName,"",15);
       	 		}
			}
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT										
			if (strncasecmp((char *)mod->Module_Name,"INITRD",8) == 0)
			{
				rootisinitrd = 1; //encrypt mode of secure boot should has initrd to luanch root					
				RootMtdNo = MtdPartition;	
				initrd_address =  le32_to_host(mod->Module_Location);
				initrdlen = le32_to_host(mod->Module_Size);			
				printf("Found Encrypt INITRD Image for Root File System @ /dev/mtdblock%d flash address %lx size %lx\n",RootMtdNo,initrd_address,initrdlen);

			}
#endif	
			if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
				printf("%s @ /dev/mtdblock%d Address %lx\n",mod_Name, MtdPartition, startaddress + le32_to_host(mod->Module_Location));

			MtdPartition++;
		}

		if (le16_to_host(mod->Module_Type) == MODULE_FPGA)
		{
			dtsaddr = startaddress + le32_to_host(mod->Module_Location);
		}



		/* Calculate the compresion Type */
		Compression = le16_to_host(mod->Module_Flags);
	    	Compression &= MODULE_FLAG_COMPRESSION_MASK;
		Compression >>= MODULE_FLAG_COMPRESSION_LSHIFT;


		/* If module to be loaded to memory */
		if (le16_to_host(mod->Module_Flags) & MODULE_FLAG_COPY_TO_RAM)
		{
			/* TODO: If compression is enabled, decompress to ram */
			if (Compression == MODULE_COMPRESSION_NONE)
			{
				if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8))
				{
					printf("Copying Module of size 0x%x From 0x%lx to 0x%x\n",
								le32_to_host(mod->Module_Size),
								startaddress+le32_to_host(mod->Module_Location),
								le32_to_host(mod->Module_Load_Address));
					ret = spi_flash_read(flash, startaddress + le32_to_host(mod->Module_Location), le32_to_host(mod->Module_Size), (void *)le32_to_host(mod->Module_Load_Address));
					if(ret)
					{
						puts("Error in reading SPI\n");
					}
				}

				if (strncasecmp((char *)mod->Module_Name,"ROOT",8) == 0)
				{
					if(rootisinitrd == 1)
					{
						initrd_address =  le32_to_host(mod->Module_Load_Address);
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT						
						initrdlen = le32_to_host(mod->Module_Size);
						initrd_address =  le32_to_host(mod->Module_Location);
#endif						
						printf("INITRD Image moved to 0x%lx\n",initrd_address);
					}
				}
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT										
				if (strncasecmp((char *)mod->Module_Name,"INITRD",8) == 0)
				{
					if(rootisinitrd == 1)
					{
						initrd_address =  le32_to_host(mod->Module_Load_Address);
						initrdlen = le32_to_host(mod->Module_Size);			
						printf("Encrypt INITRD Image moved to 0x%lx\n",initrd_address);
					}
				}
#endif							
			}
			else
			{
				/* TODO: If compression is enabled, decompress to ram */
				printf("ERROR: Compression support not present in U-Boot\n");
			}
		}

		/* If no other previous module to be executed and this module to
		 * be executed. Save the ExecuteAddr for later execution */
		if ((le16_to_host(mod->Module_Flags) & MODULE_FLAG_EXECUTE)
						&& 	(ExecuteAddr == 0xFFFFFFFF))
		{
			ExecuteType =le16_to_host(mod->Module_Type);
			if (le16_to_host(mod->Module_Flags) & MODULE_FLAG_COPY_TO_RAM){
				ExecuteAddr =le32_to_host(mod->Module_Load_Address);
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT				
				len = le32_to_host(mod->Module_Size);
#endif				
			}
			else
			{
				if (Compression == MODULE_COMPRESSION_NONE)
				{
					if ((fmh->FMH_Ver_Major == 1) && (fmh->FMH_Ver_Minor >= 8)){
						ExecuteAddr = startaddress + le32_to_host(mod->Module_Location);
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT						
						len = le32_to_host(mod->Module_Size);
#endif						
					}
				}
				else
					printf("ERROR: Compressed Module cannot be XIP\n");
			}
		}

		/* Skip the Sectors occupied by the Module */
Skip:
		if (i*SectorSize > le32_to_host(mod->Module_Location)) /* Special case of AltFMH (FMH location > Module_Location */
				SkipSize=SectorSize;
		else
			/* Skip the Sectors occupied by the Module */
			SkipSize = le32_to_host(fmh->FMH_AllocatedSize);
		while ((SkipSize > 0) && (i < SectorCount))
		{
			/*if (i == (SectorCount-1))
				SectorSize= flinfo->size - flinfo->start[i];
			else
				SectorSize = flinfo->start[i+1]-flinfo->start[i];
			*/
			SkipSize-=SectorSize;
			i++;
		}
	}	/* For Scan */

#endif
        #ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_SUPPORT
		#if defined (CONFIG_SPX_FEATURE_DEDICATED_SPI_FLASH_BANK)
                /* In case of dedicated SPI, SPI need to be selected based on image to boot
                 * so passing image to boot also to hrot_finish() incase of dedicated SPI 
                 */
                image = imagetoboot;
                retval = hrot_finish(startaddress, image);
		#else
                retval = hrot_finish(startaddress);
		#endif
                if(retval){
                        printf("Signature verification failed, halting boot!\n\n");
		#ifdef CONFIG_SPX_FEATURE_FAIL_SAFE_BOOTING
			while(true)
                        {
			    udelay(10000);
                        }
		#else
                        return retval;
		#endif
                }
                else{
                        printf("Signature verification passed\n");
                }

        #endif

	/* Create the bootarguments */
#if defined( CONFIG_SPX_FEATURE_MMC_BOOT ) || defined (CONFIG_SPX_FEATURE_HW_EMMC_BOOT)
	if (1)
#else
	if (RootMtdNo > 0) 
#endif
	{
		// Some flash does auto protect on powerup. Linux MTD as of now will return 
        // error on writes to protected blocks. This will create problems in JFFS2 
		// writes. So unprotect all blocks before booting to linux
		argv[0] = &Command[0];
		argv[1] = "off";
		argv[2] = "all";
		argv[3] = NULL;
		//do_protect (NULL,0,3,argv); //TBD
#if  defined(CONFIG_SPX_FEATURE_MMC_BOOT ) || defined (CONFIG_SPX_FEATURE_HW_EMMC_BOOT) 
		Get_bootargs(bootargs,rootisinitrd,RootMtdNo,1);
#else
		Get_bootargs(bootargs,rootisinitrd,RootMtdNo,0);
#endif
/*
		//we found root mtd.now we see if it is initrd
		if(rootisinitrd == 1)
		{
			sprintf(bootargs,"root=/dev/ramdisk ro ip=none ramdisk_blocksize=4096 ");
		}
		else
		{
			sprintf(bootargs,"root=/dev/mtdblock%d ro ip=none ",RootMtdNo);
		}
*/
		if (silent > 1)
		{
			strcat(bootargs,"console=");
#ifdef CONFIG_SPX_FEATURE_GLOBAL_CONSOLE_TTY
			strcat(bootargs,CONFIG_SPX_FEATURE_GLOBAL_CONSOLE_TTY);
#else
			strcat(bootargs,"ttyS0");
#endif
			strcat(bootargs,",");
			strcat(bootargs,baudrate_str);
			strcat(bootargs," bootprogress");
		}
		else
		{
			if (silent == 1)
				strcat(bootargs,"console=null");
			else
			{
				strcat(bootargs,"console=");
#ifdef CONFIG_SPX_FEATURE_GLOBAL_CONSOLE_TTY
				strcat(bootargs,CONFIG_SPX_FEATURE_GLOBAL_CONSOLE_TTY);
#else
				strcat(bootargs,"ttyS0");
#endif
				strcat(bootargs,",");
				strcat(bootargs,baudrate_str);
			}
		}
	
		if (FSName[0] != 0)
		{
			strcat(bootargs," rootfstype=");
			strcat(bootargs,FSName);
		}

#ifdef CONFIG_EXTRA_BOOTARGS 
		strcat(bootargs," " CONFIG_EXTRA_BOOTARGS);
#endif
#ifdef CONFIG_BOOTLOGO_SUPPORT
		strcat(bootargs,bootlogo_addr);
#endif
		sprintf(imagebooted," imagebooted=%d",imagetoboot);
		strcat(bootargs,imagebooted);		

        side = env_get("goldenside");
        if (side == NULL) 
        {
            printf("Booting from Primary side\n");
            golden_side = 0;
        }
        else
        {
            golden_side = *side - 48;
        }

        if (golden_side)
        {
            sprintf(goldenside, " goldenside=1");
            strcat(bootargs,goldenside); 
        }
	}

	/* Check if anything to be executed */
	if (ExecuteAddr != 0xFFFFFFFF)
	{
		/* Form Arguments */
		if(rootisinitrd != 1)
		{
			sprintf(AddrStr,"0x%lx",ExecuteAddr);
			sprintf(dtsaddrstr,"0x%lx",dtsaddr);
			argv[0] = &Command[0];
			argv[1] = &AddrStr[0];
			argv[2] = "-";
			argv[3] = &dtsaddrstr[0];
			argv[4] = NULL;
		}
		else
		{
#ifdef CONFIG_SPX_FEATURE_SECURE_BOOT_ENCRYPTION_SUPPORT	
			sprintf(&aesCMD[2][0],"0x%x",SECURE_KEY_LOADADDR);
			sprintf(&aesCMD[3][0],"0x%x",SECURE_IV_LOADADDR);			

			printf("Decrypt kernel_fit to 0x%x ...",UIMAGE_LOADADDR);            
			sprintf(&aesCMD[4][0],"0x%x",UIMAGE_LOADADDR);
			sprintf(AddrStr,"0x%lx",ExecuteAddr);
			sprintf(lenStr,"0x%lx",len);
			argv[0] = &aesCMD[0][0];
			argv[1] = &aesCMD[1][0];
			argv[2] = &aesCMD[2][0];
			argv[3] = &aesCMD[3][0];
			argv[4] = &AddrStr[0];
			argv[5] = &aesCMD[4][0];
			argv[6] = &lenStr[0];
			retval =  do_aes(NULL,0,7,argv);			
			if(retval == 0) { printf("Success\n"); }  else { printf("Failed\n"); return retval;}
			printf("Decrypt InitRD to 0x%x ...",INITRD_LOADADDR);
			sprintf(&aesCMD[4][0],"0x%x",INITRD_LOADADDR);
			sprintf(INITRDAddrStr,"0x%lx",initrd_address);
			sprintf(INITRDLenStr,"0x%lx",initrdlen);
			argv[0] = &aesCMD[0][0];
			argv[1] = &aesCMD[1][0];
			argv[2] = &aesCMD[2][0];
			argv[3] = &aesCMD[3][0];
			argv[4] = &INITRDAddrStr[0];
			argv[5] = &aesCMD[4][0];
			argv[6] = &INITRDLenStr[0];
			retval =  do_aes(NULL,0,7,argv);
			if(retval == 0) { printf("Success\n"); }  else { printf("Failed\n"); return retval;}
			sprintf(AddrStr,"0x%x",UIMAGE_LOADADDR);
			sprintf(INITRDAddrStr,"0x%x",INITRD_LOADADDR);
			sprintf(dtsaddrstr,"0x%lx",dtsaddr); 		
#else
			sprintf(AddrStr,"0x%lx",ExecuteAddr);
			sprintf(INITRDAddrStr,"0x%lx",initrd_address);
			sprintf(dtsaddrstr,"0x%lx",dtsaddr);			
#endif		
			argv[0] = &Command[0];
			argv[1] = &AddrStr[0];
			argv[2] = &INITRDAddrStr[0];
			argv[3] = &dtsaddrstr[0];
			argv[4] = NULL;
		}

		/* If module is a ELF Executable */
		if (ExecuteType == MODULE_ELF)
		{
			if (silent == 1)
				console_assign(stdout,"nulldev");
			retval = do_bootelf(NULL,0,2,argv);
			console_assign(stdout,"serial");
			return retval;
		}

		/* If module is a U-Boot Format Linux Image */
		if (ExecuteType == MODULE_PIMAGE)
		{
			printf("Booting from MODULE_PIMAGE ...\n");
			printf("Bootargs = [%s]\n",bootargs);
			env_set("bootargs",bootargs);
			if (silent == 1)
				console_assign(stdout,"nulldev");
			if(rootisinitrd != 1)
			{
				retval =  do_bootm(NULL,0,2,argv);
			}
			else
			{
				//env_set("initrd_high","off");
				retval = do_bootm(NULL,0,3,argv);
			}
			console_assign(stdout,"serial");
			printf("Failed\n");
			return retval;
		}

		/* Other Executable modules, jump directly */
		if ((ExecuteType == MODULE_KERNEL) || (ExecuteType == MODULE_UNKNOWN))
		{
			if (silent == 1)
				console_assign(stdout,"nulldev");
			//retval =  do_go(NULL,0,2,argv); TBD
	
			console_assign(stdout,"serial");
			return retval;
		}
	}

	/* If PathID is 1 (OS) and nothing was executed, try booting
	 * kernel from JFFS2 File system if any available
	 */
	if ((PathID == 1) && (RootMtdNo > 0))
	{
#if (CONFIG_CMD_JFFS2)
		printf("Booting from image in %s ...\n",KERNEL_FILE);
		printf("Bootargs = [%s]\n",bootargs);
		env_set("bootargs",bootargs);
		if (silent == 1)
			console_assign(stdout,"nulldev");
		/* Change active JFFS2 partition to wherever  (Root FS ) */
		sprintf(AddrStr,"%d",RootMtdNo-1);	/* -1 because Zero Based */
		argv[0] = &Command[0];
		argv[1] = &AddrStr[0];
		argv[2] = NULL;
		do_jffs2_chpart(NULL,0,2,argv);

		/* Load linux kernel into memory */
		sprintf(AddrStr,"0x%x",KERNEL_LOADADDR);
		argv[0] = &Command[0];
		argv[1] = &AddrStr[0];
		argv[2] = KERNEL_FILE;
		argv[3] = NULL;
		if (do_jffs2_fsload(NULL,0,3,argv) == 0 )
		{
			argv[2] = NULL;
			/* Boot the kernel from memory */
			retval = do_bootm(NULL,0,2,argv);
			console_assign(stdout,"serial");
			printf("Failed\n");
			return retval;
		}
		console_assign(stdout,"serial");
#else
        printf("Error locating Kernel. Reset the board\n");
#ifdef  CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
        TriggerWDT2();
#endif
#endif                
		printf("Unable to locate %s\n",KERNEL_FILE);
	}

#if defined (CONFIG_CMD_EXT4) && defined (CONFIG_CMD_MMC) && ( defined (CONFIG_SPX_FEATURE_MMC_BOOT) || defined (CONFIG_SPX_FEATURE_HW_EMMC_BOOT) )
	printf("Booting from emmc/sd using image %s ...\n",KERNEL_FILE);
	printf("Bootargs = [%s]\n",bootargs);
	env_set("bootargs",bootargs);
	if (silent == 1)
		console_assign(stdout,"nulldev");

	retval = snprintf(AddrStr,128,"0x%x",CONFIG_SYS_LOAD_ADDR);
	if(retval < 0 || retval >= 128)
	{
		return retval;
	}

	strncpy(bootpart,&bootargs[10],9);//Copy boot partition from bootargs to bootpart 
	str_pos = strspn(bootpart,"mmcblk");
	devicenumber = simple_strtoul( (bootpart + str_pos), NULL, 10);
	str_pos += 2;

#if CONFIG_SD_BOOT_SELECTOR 
	bootselect = env_get("sdbootselector");
	str_pos = simple_strtoul(bootselect,NULL,10);	
#else
	strncpy(partition,&bootpart[str_pos],strlen(&bootpart[str_pos]));
	str_pos = simple_strtoul(partition,NULL,10);
	memset(partition,0,sizeof(partition));
#endif
	retval = snprintf(partition,128,"%d:%d", devicenumber, str_pos);
	if(retval < 0 || retval >= 128)
	{
		return retval;
	}

	argv[0] = "ext4load";
	argv[1] = "mmc";
	argv[2] = &partition[0]; /* It is assumed that boot partition will be in slot 0 */
	argv[3] = &AddrStr[0];
	argv[4] = KERNEL_FILE;
	argv[5] = NULL;
	printf(" partition is %s addrstr %s \n", partition, AddrStr);

	if(do_ext4_load(NULL,0,5,argv) == 0)
	{
		
		argv[0] = "bootm";
		retval = do_bootm(NULL,0,1,argv);
		/*retval = snprintf(AddrStr2,128,"0x%x",CONFIG_SYS_LOAD_DTB_ADDR);
		if(retval < 0 || retval >= 128)
		{
			return retval;
		}
	
		argv[0] = "ext4load";
		argv[1] = "mmc";
		argv[2] = &partition[0]; // It is assumed that boot partition will be in slot 0 
		argv[3] = &AddrStr2[0];
		argv[4] = KERNEL_DTB;
		argv[5] = NULL;

		if(do_ext4_load(NULL,0,5,argv) == 0)
		{
			argv[0] = &Command[0];
			argv[1] = &AddrStr[0];
			argv[2] = "-";
			argv[3] = &AddrStr2[0];
			argv[4] = NULL;
			retval = do_bootm(NULL,0,4,argv);
			console_assign(stdout,"serial");
			printf("Failed\n");
			return retval;
		}*/
	}
	console_assign(stdout,"nulldev");
	printf("Unable to locate %s\n",KERNEL_FILE);
	UpdateFirmware();
#else
   printf("Error locating Kernel. Reset the board\n");
#ifdef CONFIG_SPX_FEATURE_GLOBAL_DUAL_IMAGE_SUPPORT
	TriggerWDT2();
#endif
#endif

	UpdateFirmware();
	/* Module Type JFFS and JFFS2 are File System  - Not executable */
	/* Module Type FIRMWARE is a information module- Not Executable */
	/* Module Type FPGA has FPGA microcodes - Not Executable by CPU */
	/* Module Type BOOT LOADER is loaded automatically */
#endif
	return 0;
}

