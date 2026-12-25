
void kp_blink(uint32_t delay,uint32_t times){
        for(int i=0;i<times;i++){
                KP_BL_set(KP_BL_ON);
                delay_ms(delay);
                KP_BL_set(KP_BL_OFF);
                delay_ms(delay);
        }
}
