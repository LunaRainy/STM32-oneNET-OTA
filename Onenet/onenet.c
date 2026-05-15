/**
	************************************************************
	************************************************************
	************************************************************
	*	文件名： 	onenet.c
	*
	*	作者： 		张继瑞
	*
	*	日期： 		2017-05-08
	*
	*	版本： 		V1.1
	*
	*	说明： 		与onenet平台的数据交互接口层
	*
	*	修改记录：	V1.0：协议封装、返回判断都在同一个文件，并且不同协议接口不同。
	*				V1.1：提供统一接口供应用层使用，根据不同协议文件来封装协议相关的内容。
	************************************************************
	************************************************************
	************************************************************
**/

//单片机头文件
#include "stm32f10x.h"

//网络设备
#include "esp8266.h"

//协议文件
#include "onenet.h"
#include "mqttkit.h"

//硬件驱动
#include "bsp_usart.h"
#include "bsp_delay.h"
#include "bsp_led.h"
#include "bsp_Alarm.h"

//OTA 模块
#include "esp8266_ota.h"
#include "ota_tcp.h"

//C库
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "cJSON.h"

//产品ID
#define PROID		"xfXU3k5E92"

//Token
#define TOKEN	"version=2018-10-31&res=products%2FxfXU3k5E92%2Fdevices%2Fdevice1&et=1840712075&method=md5&sign=O3tNBPrwQTfiznKw5Ud2ew%3D%3D"

//设备名称
#define DEVID		"device1"

extern unsigned char esp8266_buf[512];
extern uint8_t Alarm_flag;
//==========================================================
//	函数名称：	OneNet_DevLink
//
//	函数功能：	与onenet创建连接
//
//	入口参数：	无
//
//	返回参数：	1-成功	0-失败
//
//	说明：		与onenet平台建立连接
//==========================================================
_Bool OneNet_DevLink(void)
{
	
	MQTT_PACKET_STRUCTURE mqttPacket = {NULL, 0, 0, 0};					//协议包

	unsigned char *dataPtr;
	int i = 0;
	_Bool status = 1;
	
	UsartPrintf(USART_DEBUG, "OneNet_DevLink\r\n"
							"PROID: %s,	TOKEN: %s, DEVID:%s\r\n"
                        , PROID, TOKEN, DEVID);
	
	if(MQTT_PacketConnect(PROID, TOKEN, DEVID, 256, 1, MQTT_QOS_LEVEL0, NULL, NULL, 0, &mqttPacket) == 0)
	{
		ESP8266_SendData(mqttPacket._data, mqttPacket._len);			//上传平台
		dataPtr = ESP8266_GetIPD(250);									//等待平台响应

		if(dataPtr != NULL)
		{	
			if(MQTT_UnPacketRecv(dataPtr) == MQTT_PKT_CONNACK)
			{
				switch(MQTT_UnPacketConnectAck(dataPtr))
				{
					case 0:UsartPrintf(USART_DEBUG, "Tips:	连接成功\r\n");status = 0;break;
					
					case 1:UsartPrintf(USART_DEBUG, "WARN:	连接失败：协议错误\r\n");break;
					case 2:UsartPrintf(USART_DEBUG, "WARN:	连接失败：非法的clientid\r\n");break;
					case 3:UsartPrintf(USART_DEBUG, "WARN:	连接失败：服务器失败\r\n");break;
					case 4:UsartPrintf(USART_DEBUG, "WARN:	连接失败：用户名或密码错误\r\n");break;
					case 5:UsartPrintf(USART_DEBUG, "WARN:	连接失败：非法链接(比如token非法)\r\n");break;
					
					default:UsartPrintf(USART_DEBUG, "ERR:	连接失败：未知错误\r\n");break;
				}
			}
		}
		
		MQTT_DeleteBuffer(&mqttPacket);								//删包
	}
	else
		UsartPrintf(USART_DEBUG, "WARN:	MQTT_PacketConnect Failed\r\n");
	
	return status;
	
}

//==========================================================
//	函数名称：	OneNet_Subscribe
//
//	函数功能：	订阅
//
//	入口参数：	topics：订阅的topic
//				topic_cnt：topic个数
//
//	返回参数：	SEND_TYPE_OK-成功	SEND_TYPE_SUBSCRIBE-需要重发
//
//	说明：		
//==========================================================
void OneNet_Subscribe(const char *topics[], unsigned char topic_cnt)
{
	
	unsigned char i = 0;
	
	MQTT_PACKET_STRUCTURE mqttPacket = {NULL, 0, 0, 0};							//协议包
	
	for(; i < topic_cnt; i++)
		UsartPrintf(USART_DEBUG, "Subscribe Topic: %s\r\n", topics[i]);
	
	if(MQTT_PacketSubscribe(MQTT_SUBSCRIBE_ID, MQTT_QOS_LEVEL0, topics, topic_cnt, &mqttPacket) == 0)
	{
		ESP8266_SendData(mqttPacket._data, mqttPacket._len);					//向平台发送订阅请求
		
		MQTT_DeleteBuffer(&mqttPacket);											//删包
	}

}

//==========================================================
//	函数名称：	OneNet_Publish
//
//	函数功能：	发布消息
//
//	入口参数：	topic：发布的主题
//				msg：消息内容
//
//	返回参数：	SEND_TYPE_OK-成功	SEND_TYPE_PUBLISH-需要重送
//
//	说明：		
//==========================================================
void OneNet_Publish(const char *topic, const char *msg)
{

	MQTT_PACKET_STRUCTURE mqttPacket = {NULL, 0, 0, 0};							//协议包
	
	UsartPrintf(USART_DEBUG, "Publish Topic: %s, Msg: %s\r\n", topic, msg);
	
	if(MQTT_PacketPublish(MQTT_PUBLISH_ID, topic, msg, strlen(msg),MQTT_QOS_LEVEL0, 0, 1, &mqttPacket) == 0)
	{
		ESP8266_SendData(mqttPacket._data, mqttPacket._len);					//向平台发送订阅请求
		
		MQTT_DeleteBuffer(&mqttPacket);											//删包
	}

}

//==========================================================
//	函数名称：	OneNet_RevPro
//
//	函数功能：	平台返回数据检测
//
//	入口参数：	dataPtr：平台返回的数据
//
//	返回参数：	无
//
//	说明：		
//==========================================================
void OneNet_RevPro(unsigned char *cmd)
{
	
	MQTT_PACKET_STRUCTURE mqttPacket = {NULL, 0, 0, 0};								//协议包
	
	char *req_payload = NULL;
	char *cmdid_topic = NULL;
	
	unsigned short topic_len = 0;
	unsigned short req_len = 0;
	
	unsigned char type = 0;
	unsigned char qos = 0;
	static unsigned short pkt_id = 0;
	
	short result = 0;
	cJSON *json, *params_json, *led_json,*Alarm_json;
	char *dataPtr = NULL;
	char numBuf[10];
	int num = 0;
	
	type = MQTT_UnPacketRecv(cmd);
	switch(type)
	{
		case MQTT_PKT_CMD:															//命令下发
			
			result = MQTT_UnPacketCmd(cmd, &cmdid_topic, &req_payload, &req_len);	//解出topic和消息体
			if(result == 0)
			{
				UsartPrintf(USART_DEBUG, "cmdid: %s, req: %s, req_len: %d\r\n", cmdid_topic, req_payload, req_len);
				
				if(MQTT_PacketCmdResp(cmdid_topic, req_payload, &mqttPacket) == 0)	//命令回复组包
				{
					UsartPrintf(USART_DEBUG, "Tips:	Send CmdResp\r\n");
					
					ESP8266_SendData(mqttPacket._data, mqttPacket._len);			//回复命令
					MQTT_DeleteBuffer(&mqttPacket);									//删包
				}
			}
		
		break;
			
		case MQTT_PKT_PUBLISH:														//接收的Publish消息
		
			result = MQTT_UnPacketPublish(cmd, &cmdid_topic, &topic_len, &req_payload, &req_len, &qos, &pkt_id);
			if(result == 0)
			{
				UsartPrintf(USART_DEBUG, "topic: %s, topic_len: %d, payload: %s, payload_len: %d\r\n",
																	cmdid_topic, topic_len, req_payload, req_len);
				
				// 对数据包req_payload进行JSON格式解析
				json = cJSON_Parse(req_payload);
				params_json = cJSON_GetObjectItem(json,"params");
				led_json = cJSON_GetObjectItem(params_json,"LED");
				Alarm_json = cJSON_GetObjectItem(params_json,"Alarm");
				if(led_json != NULL)
				{
					if(led_json->type == cJSON_True) 
					{
							LED_ON();
					}
					else 
					{
							LED_OFF();
					}
				}	
				if(Alarm_json != NULL)
				{
					if(Alarm_json->type == cJSON_True) 
					{
							Alarm_flag = 1;
							UsartPrintf(USART_DEBUG, "Alarm_flag = 1\r\n");									
					}
					else 
					{
							Alarm_flag = 0;
							UsartPrintf(USART_DEBUG, "Alarm_flag = 0\r\n");					
					}
				}
				
				/* === OTA 升级命令解析 (云平台推送: 主要用于调试/备选) === */
				{
					cJSON *ota_json = cJSON_GetObjectItem(params_json, "OTA_Opr");
					if(ota_json != NULL && ota_json->valuestring != NULL)
					{
						/* OTA_Opr 的值格式："start,total_len,crc32" 或 "data,offset,hexdata" 或 "finish" */
						char *ota_cmd = ota_json->valuestring;
						
						if(strstr(ota_cmd, "start,") == ota_cmd)
						{
							/* 启动 OTA 升级 */
							uint32_t total_len = 0;
							uint32_t crc32 = 0;
							sscanf(ota_cmd, "start,%d,%x", &total_len, &crc32);
							
							if(OTA_Start(total_len, crc32) == 0)
							{
								UsartPrintf(USART_DEBUG, "OTA Start OK: len=%d, crc=0x%X\r\n", total_len, crc32);
							}
							else
							{
								UsartPrintf(USART_DEBUG, "OTA Start FAILED\r\n");
							}
						}
						else if(strstr(ota_cmd, "data,") == ota_cmd)
						{
							/* 接收固件数据包 */
							uint32_t offset = 0;
							uint16_t data_len = 0;
							uint8_t data_buf[128];
							char hex_str[3];
							uint32_t i, j;
							char *hex_start = NULL;
							
							/* 解析 "data,offset,len,hexstring" */
							sscanf(ota_cmd, "data,%d,%d,", &offset, &data_len);
							
							/* 找到 hex 数据的起始位置 */
							hex_start = strchr(ota_cmd + 5, ',');
							if(hex_start) hex_start = strchr(hex_start + 1, ',');
							if(hex_start) hex_start = strchr(hex_start + 1, ',');
							if(hex_start)
							{
								hex_start++; /* 跳过逗号 */
								
								/* 限制数据长度不超过缓冲区和解析上限 */
								if(data_len > sizeof(data_buf)) data_len = sizeof(data_buf);
								
						/* 将 hex 字符串转为二进制 */
								for(i = 0, j = 0; i < sizeof(data_buf) && hex_start[j] != '\0' && hex_start[j+1] != '\0'; i++, j += 2)
								{
									hex_str[0] = hex_start[j];
									hex_str[1] = hex_start[j+1];
									hex_str[2] = '\0';
									data_buf[i] = (uint8_t)strtol(hex_str, NULL, 16);
								}
								
								/* 使用实际解析的字节数（可能有截断） */
								if(i < data_len) data_len = (uint16_t)i;
								
								if(OTA_WriteData(offset, data_buf, data_len) == 0)
								{
									UsartPrintf(USART_DEBUG, "OTA Data OK: offset=%d, len=%d\r\n", offset, data_len);
								}
								else
								{
									UsartPrintf(USART_DEBUG, "OTA Data FAILED\r\n");
								}
							}
						}
						else if(strcmp(ota_cmd, "finish") == 0)
						{
							/* 完成 OTA 升级 */
							if(OTA_Finish() == 0)
							{
								UsartPrintf(USART_DEBUG, "OTA Finish OK! Rebooting...\r\n");
								
								/* 延时一会让串口输出完毕 */
								DelayXms(100);
								
								/* 复位 MCU，启动 Bootloader 执行固件拷贝 */
								NVIC_SystemReset();
							}
							else
							{
								UsartPrintf(USART_DEBUG, "OTA Finish FAILED (CRC?)\r\n");
								OTA_Cancel();
							}
						}
						else if(strcmp(ota_cmd, "cancel") == 0)
						{
							OTA_Cancel();
							UsartPrintf(USART_DEBUG, "OTA Cancelled\r\n");
						}
					}
				}
				
				cJSON_Delete(json);
			}
		break;
			
		case MQTT_PKT_PUBACK:														//发送Publish消息，平台回复的Ack
		
			if(MQTT_UnPacketPublishAck(cmd) == 0)
				UsartPrintf(USART_DEBUG, "Tips:	MQTT Publish Send OK\r\n");
			
		break;
			
		case MQTT_PKT_PUBREC:														//发送Publish消息，平台回复的Rec，设备需回复Rel消息
		
			if(MQTT_UnPacketPublishRec(cmd) == 0)
			{
				UsartPrintf(USART_DEBUG, "Tips:	Rev PublishRec\r\n");
				if(MQTT_PacketPublishRel(MQTT_PUBLISH_ID, &mqttPacket) == 0)
				{
					UsartPrintf(USART_DEBUG, "Tips:	Send PublishRel\r\n");
					ESP8266_SendData(mqttPacket._data, mqttPacket._len);
					MQTT_DeleteBuffer(&mqttPacket);
				}
			}
		
		break;
			
		case MQTT_PKT_PUBREL:														//收到Publish消息，设备回复Rec后，平台回复的Rel，设备需再回复Comp
			
			if(MQTT_UnPacketPublishRel(cmd, pkt_id) == 0)
			{
				UsartPrintf(USART_DEBUG, "Tips:	Rev PublishRel\r\n");
				if(MQTT_PacketPublishComp(MQTT_PUBLISH_ID, &mqttPacket) == 0)
				{
					UsartPrintf(USART_DEBUG, "Tips:	Send PublishComp\r\n");
					ESP8266_SendData(mqttPacket._data, mqttPacket._len);
					MQTT_DeleteBuffer(&mqttPacket);
				}
			}
		
		break;
		
		case MQTT_PKT_PUBCOMP:													//发送Publish消息，平台返回Rec，设备回复Rel，平台再返回的Comp
		
			if(MQTT_UnPacketPublishComp(cmd) == 0)
			{
				UsartPrintf(USART_DEBUG, "Tips:	Rev PublishComp\r\n");
			}
		
		break;
			
		case MQTT_PKT_SUBACK:														//发送Subscribe消息的Ack
		
			if(MQTT_UnPacketSubscribe(cmd) == 0)
				UsartPrintf(USART_DEBUG, "Tips:	MQTT Subscribe OK\r\n");
			else
				UsartPrintf(USART_DEBUG, "Tips:	MQTT Subscribe Err\r\n");
		
		break;
			
		case MQTT_PKT_UNSUBACK:													//发送UnSubscribe消息的Ack
		
			if(MQTT_UnPacketUnSubscribe(cmd) == 0)
				UsartPrintf(USART_DEBUG, "Tips:	MQTT UnSubscribe OK\r\n");
			else
				UsartPrintf(USART_DEBUG, "Tips:	MQTT UnSubscribe Err\r\n");
		
		break;
		
		default:
			result = -1;
		break;
	}
	
	ESP8266_Clear();									//清空缓存
	
	if(result == -1)
		return;
	
	if(type == MQTT_PKT_CMD || type == MQTT_PKT_PUBLISH)
	{
		MQTT_FreeBuffer(cmdid_topic);
		MQTT_FreeBuffer(req_payload);
	}

}
