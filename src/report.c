/* File: report.c */

#define _GNU_SOURCE
#include "angband.h"

#ifdef WORLD_SCORE

#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>
#include <string.h>

//v2.1.7
#if defined(USE_WINHTTP)
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#elif defined(WINDOWS)
#include <winsock.h>
#elif defined(MACINTOSH)
#include <OpenTransport.h>
#include <OpenTptInternet.h>
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <sys/time.h>

#include <setjmp.h>
#include <signal.h>
#endif

/*
 * internet resource value
 */
///system
#define HTTP_PROXY ""                   /* Default proxy url */
#define HTTP_PROXY_PORT 0               /* Default proxy port */
#define HTTP_TIMEOUT    20              /* Timeout length (second) */

#ifdef SCORE_SERVER_TEST

//テストサーバ
#define SCORE_SERVER "gensoband.main.jp"    /* Default score server url */
#define SCORE_PORT 80                   /* Default score server port */
#define SCORE_PATH "/score_test/receive_httppost.cgi"


//ローカルテストサーバ
//#define SCORE_SERVER "localhost"    /* Default score server url */
//#define SCORE_PORT 8080                   /* Default score server port */
//#define SCORE_PATH "/cgi-bin/score_test/receive_httppost_cgi.py"


#else
//v2.1.0 スコアサーバアドレス変更
#define SCORE_SERVER "gensoband.main.jp"    /* Default score server url */
#define SCORE_PORT 80                   /* Default score server port */
#define SCORE_PATH "/score/receive_httppost.cgi"


#endif



#define MULTIPART_BOUNDARY	"---------------------------8721656041911415653955004"

/*
 * simple buffer library
 */

typedef struct {
	size_t max_size;
	size_t size;
	char *data;
} BUF;

#define	BUFSIZE	(65536)

static BUF* buf_new(void)
{
	BUF *p;

	if ((p = malloc(sizeof(BUF))) == NULL)
		return NULL;

	p->size = 0;
	p->max_size = BUFSIZE;
	if ((p->data = malloc(BUFSIZE)) == NULL)
	{
		free(p);
		return NULL;
	}
	return p;
}

static void buf_delete(BUF *b)
{
	free(b->data);
	free(b);
}

static int buf_append(BUF *buf, const char *data, size_t size)
{
	while (buf->size + size > buf->max_size)
	{
		char *tmp;
		if ((tmp = malloc(buf->max_size * 2)) == NULL) return -1;

		memcpy(tmp, buf->data, buf->max_size);
		free(buf->data);

		buf->data = tmp;

		buf->max_size *= 2;
	}
	memcpy(buf->data + buf->size, data, size);
	buf->size += size;

	return buf->size;
}

static int buf_sprintf(BUF *buf, const char *fmt, ...)
{
	int		ret;
	char	tmpbuf[8192];
	va_list	ap;

	va_start(ap, fmt);
#if defined(HAVE_VSNPRINTF)
	ret = vsnprintf(tmpbuf, sizeof(tmpbuf), fmt, ap);
#else
	ret = vsprintf(tmpbuf, fmt, ap);
#endif
	va_end(ap);

	if (ret < 0) return -1;

#if ('\r' == 0x0a && '\n' == 0x0d)
	{
		/*
		 * Originally '\r'= CR (= 0x0d) and '\n'= LF (= 0x0a)
		 * But for MPW (Macintosh Programers Workbench), these
		 * are reversed so that '\r'=LF and '\n'=CR unless the
		 * -noMapCR option is not defined.
		 *
		 * We need to swap back these here since the score
		 * dump text should be written using LF as the end of
		 * line.
		 */
		char *ptr;
		for (ptr = tmpbuf; *ptr; ptr++)
		{
			if (0x0d == *ptr) *ptr = 0x0a;
		}
	}
#endif

	ret = buf_append(buf, tmpbuf, strlen(tmpbuf));

	return ret;
}

#if 0
static int buf_read(BUF *buf, int fd)
{
	int len;
#ifndef MACINTOSH
	char tmp[BUFSIZE];
#else
	char *tmp;

	tmp = calloc( BUFSIZE , sizeof(char) );
#endif

	while ((len = read(fd, tmp, BUFSIZE)) > 0)
		buf_append(buf, tmp, len);

	return buf->size;
}
#endif

#if 0
static int buf_write(BUF *buf, int fd)
{
	write(fd, buf->data, buf->size);

	return buf->size;
}

static int buf_search(BUF *buf, const char *str)
{
	char *ret;

	ret = my_strstr(buf->data, str);

	if (!ret) return -1;

	return ret - buf->data;
}

static BUF * buf_subbuf(BUF *buf, int pos1, size_t sz)
{
	BUF *ret;

	if (pos1 < 0) return NULL;

	ret = buf_new();

	if (sz <= 0) sz = buf->size - pos1;

	buf_append(ret, buf->data + pos1, sz);

	return ret;
}
#endif

//v2.1.7
#if !defined(USE_WINHTTP)
static void http_post(int sd, cptr url, BUF *buf)
{
	BUF *output;
	output = buf_new();

/*:::スコアサーバに送信するHTMLヘッダを形成*/
	buf_sprintf(output, "POST %s HTTP/1.1\r\n",url);
	buf_sprintf(output, "Connection: Keep-Alive\r\n");//追加
	buf_sprintf(output, "User-Agent: Hengband_Katte_Ban\r\n");//v1.1.25
	buf_sprintf(output, "Host: %s:%d\r\n",SCORE_SERVER,SCORE_PORT);
	buf_sprintf(output, "Accept: text/html\r\n");//v1.1.25
	buf_sprintf(output, "Content-Type: multipart/form-data; boundary=%s\r\n",MULTIPART_BOUNDARY);
	buf_sprintf(output, "Content-Length: %d\r\n", buf->size);
	buf_sprintf(output, "\r\n");
	buf_append(output, buf->data, buf->size);
	soc_write(sd, output->data, output->size);
}
#endif /* !USE_WINHTTP */

/* キャラクタダンプを作って BUFに保存 */
static errr make_dump(BUF* dumpbuf)
{
	char		buf[1024];
	FILE *fff;
	char file_name[1024];

	/* Open a new file */
	fff = my_fopen_temp(file_name, 1024);
	if (!fff)
	{
#ifdef JP
		msg_format("一時ファイル %s を作成できませんでした。", file_name);
#else
		msg_format("Failed to create temporary file %s.", file_name);
#endif
		msg_print(NULL);
		return 1;
	}

	/* 一旦一時ファイルを作る。通常のダンプ出力と共通化するため。 */
	(void)make_character_dump(fff);

	/* Close the file */
	my_fclose(fff);

	/* Open for read */
	fff = my_fopen(file_name, "r");

	if (!fff)
	{
#ifdef JP
		msg_format("ダンプファイル %s へのアクセスに失敗しました。", file_name);
#else
		msg_format("Failed to create temporary file %s.", file_name);
#endif
		msg_print(NULL);
		return 1;
	}

	while (fgets(buf, 1024, fff))
	{
		(void)buf_sprintf(dumpbuf, "%s", buf);
	}

	/* Close the file */
	my_fclose(fff);

	/* Remove the file */
	fd_kill(file_name);

	/* Success */
	return (0);
}

/*
 * Make screen dump to buffer
 */
/*:::スクリーンショットをhtmlで撮る　詳細未読*/
cptr make_screen_dump(void)
{
	BUF *screen_buf;
	int y, x, i;
	cptr ret;

	byte a = 0, old_a = 0;
	char c = ' ';

	static cptr html_head[] = {
		"<html>\n<body text=\"#ffffff\" bgcolor=\"#000000\">\n",
		"<pre>",
		0,
	};
	static cptr html_foot[] = {
		"</pre>\n",
		"</body>\n</html>\n",
		0,
	};

	bool old_use_graphics = use_graphics;

	int wid, hgt;


	Term_get_size(&wid, &hgt);

	/* Alloc buffer */
	screen_buf = buf_new();
	if (screen_buf == NULL) return (NULL);

	if (old_use_graphics)
	{
		/* Clear -more- prompt first */
		msg_print(NULL);

		use_graphics = FALSE;
		reset_visuals();

		/* Redraw everything */
		p_ptr->redraw |= (PR_WIPE | PR_BASIC | PR_EXTRA | PR_MAP | PR_EQUIPPY);

		/* Hack -- update */
		handle_stuff();
	}

	for (i = 0; html_head[i]; i++)
	{
		//v2.1.7
		buf_sprintf(screen_buf, "%s",html_head[i]);
		//		buf_sprintf(screen_buf, html_head[i]);
	}


	/* Dump the screen */
	for (y = 0; y < hgt; y++)
	{
		/* Start the row */
		if (y != 0)
			buf_sprintf(screen_buf, "\n");

		/* Dump each row */
		for (x = 0; x < wid - 1; x++)
		{
			int rv, gv, bv;
			cptr cc = NULL;
			/* Get the attr/char */
			(void)(Term_what(x, y, &a, &c));

			switch (c)
			{
			case '&': cc = "&amp;"; break;
			case '<': cc = "&lt;"; break;
			case '>': cc = "&gt;"; break;
#ifdef WINDOWS
			case 0x1f: c = '.'; break;
			case 0x7f: c = (a == 0x09) ? '%' : '#'; break;
#endif
			}

			a = a & 0x0F;
			if ((y == 0 && x == 0) || a != old_a) {
				rv = angband_color_table[a][1];
				gv = angband_color_table[a][2];
				bv = angband_color_table[a][3];
				buf_sprintf(screen_buf, "%s<font color=\"#%02x%02x%02x\">",
					    ((y == 0 && x == 0) ? "" : "</font>"), rv, gv, bv);
				old_a = a;
			}
			if (cc)
				buf_sprintf(screen_buf, "%s", cc);
			else
				buf_sprintf(screen_buf, "%c", c);
		}
	}
	buf_sprintf(screen_buf, "</font>");

	for (i = 0; html_foot[i]; i++)
		buf_sprintf(screen_buf, html_foot[i]);


	if(cheat_xtra)
		msg_format("screen dump size: %d byte)",screen_buf->size);

	/* Screen dump size is too big ? */
	//v1.1.28 バッファサイズを4倍にしてみる
	if (screen_buf->size + 1> SCREEN_BUF_SIZE)
	{
		msg_format("(スクリーンショットが256KBを越えました %d byte)",screen_buf->size);
		ret = NULL;
	}
	else
	{
		/* Terminate string */
		buf_append(screen_buf, "", 1);

		ret = string_make(screen_buf->data);
	}

	/* Free buffer */
	buf_delete(screen_buf);

	if (old_use_graphics)
	{
		use_graphics = TRUE;
		reset_visuals();

		/* Redraw everything */
		p_ptr->redraw |= (PR_WIPE | PR_BASIC | PR_EXTRA | PR_MAP | PR_EQUIPPY);

		/* Hack -- update */
		handle_stuff();
	}

	return ret;
}


#if !defined(USE_WINHTTP)
//v1.1.25 スコアを送信したときCGIサーバからのメッセージを表示してみる
static bool http_get_msg(int sd)
{
	char buf[2048];
	int read_size;
	FILE *fff;
	char file_name[1024];
	bool success = FALSE;
	bool use_tmpfile = FALSE;
	byte err_code = 0L;
	int loop_count = 0;

	path_build(file_name, sizeof(buf), ANGBAND_DIR_USER, "http_post_result.log");

	/*:::サーバからの応答をログファイルに保存 */
	fff = my_fopen(file_name, "w");
	if (!fff)
	{
		msg_format("ERROR:ファイル %s を作成できませんでした。", file_name);
		msg_print(NULL);
		//指定したファイルが開けなかった場合一時ファイルを使う
		fff = my_fopen_temp(file_name, 1024);
		if(!fff)
		{
			msg_format("ERROR:一時ファイル %s を作成できませんでした。", file_name);
			msg_format("ファイル送信に成功したかどうか確認できません！");
			msg_print(NULL);
			return TRUE;
		}
		use_tmpfile = TRUE;
	}

	while (1)
	{
		loop_count++;
        memset(buf, 0, sizeof(buf));
        read_size = recv(sd, buf, 2048, 0);
		if (read_size <= 0)
		{
			break;
		}
        else if (read_size > 0)
		{

			if(my_strstr(buf,"RECEIVE_SAVEFILE_SUCCESSFULLY"))
				success = TRUE;

			if(my_strstr(buf,"ERROR:MAINTENANCE"))
				err_code |= 0x01;
			if(my_strstr(buf,"ERROR:CROWDED"))
				err_code |= 0x02;
			if(my_strstr(buf,"ERROR:FILE_OPEN"))
				err_code |= 0x04;
			if(my_strstr(buf,"FILE_PARSE_ERROR"))
				err_code |= 0x08;
			if (my_strstr(buf, "GET_NUM_ERROR"))
				err_code |= 0x10;

			fprintf(fff,"%s",buf);

			//v2.1.0 lolipopサーバからはTransfer-Encoding: chunkedでCGI応答テキストが返ってくる。
			//chunkedのデータは"0\r\n\r\n"が送られてきて終わることになっており、これを検出してbreakしないとあちらが送信終了してるのにこちらはタイムアウトまで数十秒待ち続けるらしい。
			//本来ならchunkedの各要素のバイト数表記とメッセージ長を検証して本当にこれが末尾なのか確認すべきなんだが、
			//まあここのメッセージにこんな文字列が混ざることはほかにないはずなので超簡易処理で済ませる。
			if (my_strstr(buf, "0\r\n\r\n")) break;


        }
    }
	fprintf(fff, "recv loopcount:%d\n", loop_count);

	/* Close the file */
	my_fclose(fff);

	//失敗のときはサーバから返ってきたメッセージを画面に表示する
	if(err_code)
	{
		//v1.1.93 エラーメッセージ(htmlファイル)を画面に表示するのをやめた
#if 0
		/* Open for read */
		fff = my_fopen(file_name, "r");
		while (fgets(buf, 1024, fff))
		{
			msg_format("%s", buf);

		}
		/* Close the file */
		my_fclose(fff);
		if (use_tmpfile)	fd_kill(file_name);

#endif

		if(err_code & 0x01)
			msg_print("CGIサーバがメンテナンス中です。");
		else if(err_code & 0x02)
			msg_print("CGIサーバが混み合っています、もしくはサーバトラブルです。");
		else if(err_code & 0x04)
			msg_print("CGIサーバ内でファイルの保存に失敗しました。");
		else if(err_code & 0x08)
			msg_print("データの解析に失敗しました。");
		else if (err_code & 0x10)
			msg_print("サーバトラブルによりファイル番号の取得に失敗しました。");
		else
			msg_print("ERROR:CGIサーバからの応答が不正です");

		if(!use_tmpfile)
			msg_format("詳細はuserフォルダのログファイルを参照してください");


	}


	return success;
}
#endif /* !USE_WINHTTP */

//v2.1.7
#ifdef USE_WINHTTP

/*
 * マルチバイト文字列を wide 文字列に変換する。
 * 変換対象はホスト名・パス・ヘッダのみで、いずれも短い ASCII 文字列。
 */
static bool score_to_wide(const char* src, WCHAR* dst, int dst_chars)
{
	if (!src || !dst || dst_chars <= 0) return FALSE;
	if (MultiByteToWideChar(CP_ACP, 0, src, -1, dst, dst_chars) == 0)
		return FALSE;
	return TRUE;
}

//v2.1.7
/*
 * WinHTTP を用いてスコアサーバへ multipart/form-data を POST し、
 * 応答を解析する。
 *
 *   body        : 送信するマルチパート本体（呼び出し側が組み立てたもの）
 *   p_conn_fail : 接続そのものに失敗したときに TRUE が入る（再試行判定用）
 *
 *   戻り値      : サーバが成功マーカーを返したとき TRUE
 *
 * 従来のソケット実装との違い:
 *   ・chunked 転送は WinHTTP が自動で復号するため、"0\r\n\r\n" を
 *     自前で検出する処理が不要になった。
 *   ・応答全体をいったん蓄積してから一度だけマーカー検索するため、
 *     マーカーが recv の境界にまたがって取りこぼされる問題が無くなった。
 *   ・HTTP ステータスコードを確認するようにした。
 *   ・プロキシは OS の設定（自動構成スクリプトを含む）を使う。
 */
static bool winhttp_post_score(BUF* body, bool* p_conn_fail)
{
	HINTERNET hSession = NULL;
	HINTERNET hConnect = NULL;
	HINTERNET hRequest = NULL;
	WCHAR wHost[256];
	WCHAR wPath[512];
	WCHAR wAgent[128];
	WCHAR wHeaders[512];
	char tmp[512];
	INTERNET_PORT port;
	DWORD req_flags = 0;
	DWORD status = 0;
	DWORD status_size = sizeof(status);
	BUF* resp = NULL;
	bool success = FALSE;
	byte err_code = 0;
	char file_name[1024];
	FILE* fff;
	bool use_tmpfile = FALSE;

	DWORD hdr_len;

	/* 明示的に成功させるまでは「接続失敗」扱いにしておく */
	*p_conn_fail = TRUE;

	/* --- 各種文字列を wide に変換 --- */
	if (!score_to_wide(SCORE_SERVER, wHost, 256)) return FALSE;
	if (!score_to_wide(SCORE_PATH, wPath, 512)) return FALSE;

	sprintf(tmp, "Gensoband/%d.%d.%d", H_VER_MAJOR, H_VER_MINOR, H_VER_PATCH);
	if (!score_to_wide(tmp, wAgent, 128)) return FALSE;

	sprintf(tmp, "Content-Type: multipart/form-data; boundary=%s",
		MULTIPART_BOUNDARY);
	if (!score_to_wide(tmp, wHeaders, 512)) return FALSE;

	/* --- セッションを開く --- */
	/* AUTOMATIC_PROXY は Windows 8.1 以降。失敗したら既定設定にフォールバック */
	hSession = WinHttpOpen(wAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
		WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!hSession)
	{
		hSession = WinHttpOpen(wAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	}
	if (!hSession) goto winhttp_done;

	WinHttpSetTimeouts(hSession,
		HTTP_TIMEOUT * 1000,   /* 名前解決 */
		HTTP_TIMEOUT * 1000,   /* 接続 */
		HTTP_TIMEOUT * 1000,   /* 送信 */
		HTTP_TIMEOUT * 1000);  /* 受信 */

	/* --- 接続 --- */
#ifdef SCORE_USE_HTTPS
	port = INTERNET_DEFAULT_HTTPS_PORT;
	req_flags = WINHTTP_FLAG_SECURE;
#else
	port = (INTERNET_PORT)SCORE_PORT;
	req_flags = 0;
#endif

	hConnect = WinHttpConnect(hSession, wHost, port, 0);
	if (!hConnect) goto winhttp_done;

	hRequest = WinHttpOpenRequest(hConnect, L"POST", wPath,
		NULL, WINHTTP_NO_REFERER,
		WINHTTP_DEFAULT_ACCEPT_TYPES, req_flags);
	if (!hRequest) goto winhttp_done;

	//v2.1.7 警告除け
	hdr_len = (DWORD)wcsnlen(wHeaders, 512);

	/* --- 送信 --- */
	/* Content-Length は dwTotalLength から WinHTTP が自動で付ける */
	if (!WinHttpSendRequest(hRequest, wHeaders, hdr_len,
		(LPVOID)body->data, (DWORD)body->size,
		(DWORD)body->size, 0))
		goto winhttp_done;

	if (!WinHttpReceiveResponse(hRequest, NULL)) goto winhttp_done;

	/* ここまで到達すれば接続・送信は成功している */
	*p_conn_fail = FALSE;

	/* --- HTTP ステータスコードの確認 --- */
	if (WinHttpQueryHeaders(hRequest,
		WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
		WINHTTP_NO_HEADER_INDEX))
	{
		if (status != 200)
		{
			msg_format("CGIサーバが HTTP %lu を返しました。",
				(unsigned long)status);
		}
	}

	/* --- 応答本文を読む --- */
	resp = buf_new();
	if (!resp) goto winhttp_done;

	while (1)
	{
		DWORD avail = 0;
		DWORD read = 0;
		char chunk[2048];

		if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
		if (avail == 0) break;
		if (avail > sizeof(chunk)) avail = sizeof(chunk);
		if (!WinHttpReadData(hRequest, chunk, avail, &read)) break;
		if (read == 0) break;

		buf_append(resp, chunk, read);
	}

	/* my_strstr のために終端を付ける */
	buf_append(resp, "", 1);

	/* --- 応答をログに保存 --- */
	path_build(file_name, sizeof(file_name), ANGBAND_DIR_USER,
		"http_post_result.log");

	fff = my_fopen(file_name, "w");
	if (!fff)
	{
		fff = my_fopen_temp(file_name, 1024);
		if (fff) use_tmpfile = TRUE;
	}
	if (fff)
	{
		fprintf(fff, "HTTP status: %lu\n", (unsigned long)status);
		fwrite(resp->data, 1, resp->size - 1, fff);
		my_fclose(fff);
	}

	/* --- マーカー判定（応答全体に対して一度だけ行う） --- */
	if (my_strstr(resp->data, "RECEIVE_SAVEFILE_SUCCESSFULLY"))
		success = TRUE;

	if (my_strstr(resp->data, "ERROR:MAINTENANCE"))  err_code |= 0x01;
	if (my_strstr(resp->data, "ERROR:CROWDED"))      err_code |= 0x02;
	if (my_strstr(resp->data, "ERROR:FILE_OPEN"))    err_code |= 0x04;
	if (my_strstr(resp->data, "FILE_PARSE_ERROR"))   err_code |= 0x08;
	if (my_strstr(resp->data, "GET_NUM_ERROR"))      err_code |= 0x10;

	if (!success)
	{
		if (err_code & 0x01)
			msg_print("CGIサーバがメンテナンス中です。");
		else if (err_code & 0x02)
			msg_print("CGIサーバが混み合っています、もしくはサーバトラブルです。");
		else if (err_code & 0x04)
			msg_print("CGIサーバ内でファイルの保存に失敗しました。");
		else if (err_code & 0x08)
			msg_print("データの解析に失敗しました。");
		else if (err_code & 0x10)
			msg_print("サーバトラブルによりファイル番号の取得に失敗しました。");
		else
			msg_print("ERROR:CGIサーバからの応答が不正です");

		if (!use_tmpfile)
			msg_format("詳細はuserフォルダのログファイルを参照してください");
	}

winhttp_done:
	if (hRequest) WinHttpCloseHandle(hRequest);
	if (hConnect) WinHttpCloseHandle(hConnect);
	if (hSession) WinHttpCloseHandle(hSession);
	if (resp) buf_delete(resp);

	return success;
}

#endif /* USE_WINHTTP */

/*:::スコアを送信する*/
//v1.1.25　スコア送信復活。
//HTTPマルチパートフォームを使ってダンプテキスト、HTMLスクリーンショット、セーブファイルを送るようにした
errr report_score(void)
{
#ifdef MACINTOSH
	OSStatus err;
#else
	errr err = 0;
#endif

//v2.1.7
#if defined(WINDOWS) && !defined(USE_WINHTTP)
//#ifdef WINDOWS
	WSADATA wsaData;
	WORD wVersionRequested =(WORD) (( 1) |  ( 1 << 8));
#endif

	BUF *score;
	int sd;
	char seikakutmp[128];
	char savefilename[1024];
	bool send_savefile = TRUE;

	FILE *fp_tmp;

	score = buf_new();
/*
#ifdef JP
	sprintf(seikakutmp, "%s%s", ap_ptr->title, (ap_ptr->no ? "の" : ""));
#else
	sprintf(seikakutmp, "%s ", ap_ptr->title);
#endif

	buf_sprintf(score, "name: %s\r\n", player_name);
#ifdef JP
	buf_sprintf(score, "version: 変愚蛮怒(勝手版) %d.%d.%d\r\n",
		    H_VER_MAJOR-10, H_VER_MINOR, H_VER_PATCH);
#else
	buf_sprintf(score, "version: Hengband %d.%d.%d\n",
		    FAKE_VER_MAJOR-10, FAKE_VER_MINOR, FAKE_VER_PATCH);
#endif
	buf_sprintf(score, "score: %d\r\n", total_points_new(FALSE));
	buf_sprintf(score, "level: %d\r\n", p_ptr->lev);
	buf_sprintf(score, "depth: %d\r\n", dun_level);
	buf_sprintf(score, "maxlv: %d\r\n", p_ptr->max_plv);
	buf_sprintf(score, "maxdp: %d\r\n", max_dlv[DUNGEON_ANGBAND]);
	buf_sprintf(score, "au: %d\r\n", p_ptr->au);
	buf_sprintf(score, "turns: %d\r\n", turn_real(turn));
	buf_sprintf(score, "sex: %d\r\n", p_ptr->psex);
	buf_sprintf(score, "race: %s\r\n", rp_ptr->title);
	buf_sprintf(score, "class: %s\r\n", cp_ptr->title);
	buf_sprintf(score, "seikaku: %s\r\n", seikakutmp);
	buf_sprintf(score, "realm1: %s\r\n", realm_names[p_ptr->realm1]);
	buf_sprintf(score, "realm2: %s\r\n", realm_names[p_ptr->realm2]);
	buf_sprintf(score, "killer: %s\r\n", p_ptr->died_from);
//	buf_sprintf(score, "-----charcter dump-----\r\n");
//		buf_sprintf(score, "-----screen shot-----\r\n");
*/


/*:::スコアサーバに送信するマルチパートフォームデータを形成*/

	//スクリーンショットを送信(ボス打倒時、あるいはゲームオーバー時に作られる)
	if(!p_ptr->is_dead) //テスト用
	{
		screen_dump = make_screen_dump();
	}
	if (screen_dump)
	{
		//実際に区切りをするときはboundary=..のときより-が2つ多く要る
		buf_sprintf(score, "--%s\r\n", MULTIPART_BOUNDARY);

		//v2.1.0 python3.7では何故か知らんがFieldStorage()がバイナリを扱うためにfilenameフィールドが必須らしいので追加
		//buf_sprintf(score, "Content-Disposition: form-data; name=\"screen_shot\"\r\n");
		buf_sprintf(score, "Content-Disposition: form-data; name=\"screen_shot\"; filename=\"scr.da1\"\r\n");
		buf_sprintf(score, "Content-Type: text/html\r\n\r\n");
		//buf_sprintf(score, "Content-Type: application/octet-stream\r\n"); なぜかoctet-streamでは動かない

		buf_append(score, screen_dump, strlen(screen_dump));
	}

	//スコアダンプを送信
	{
		buf_sprintf(score, "--%s\r\n", MULTIPART_BOUNDARY);

		//buf_sprintf(score, "Content-Disposition: form-data; name=\"dump_file\"\r\n");
		buf_sprintf(score, "Content-Disposition: form-data; name=\"dump_file\"; filename=\"dump.da2\"\r\n");
		buf_sprintf(score, "Content-Type: text/html\r\n\r\n");
		//buf_sprintf(score, "Content-Type: application/octet-stream\r\n");

		make_dump(score);

	}

	//セーブファイルを送信
	{

		fp_tmp = my_fopen(savefile,"rb");
		if(!fp_tmp)
		{
			msg_format("ERROR:セーブファイル%sの取得に失敗",savefile);
			err = 1;
		}
		else
		{
			int tmp_size;
			int n;
			char *tmp_buf;

			buf_sprintf(score, "--%s\r\n", MULTIPART_BOUNDARY);
			//buf_sprintf(score, "Content-Disposition: form-data; name=\"save_file\"\r\n");
			buf_sprintf(score, "Content-Disposition: form-data; name=\"save_file\"; filename=\"save.da3\"\r\n");
			buf_sprintf(score, "Content-Type: application/octet-stream\r\n");
			buf_sprintf(score, "Content-Transfer-Encoding: binary\r\n\r\n");

			fseek(fp_tmp,0,SEEK_END);
			tmp_size = ftell(fp_tmp);
			tmp_buf = (char *)malloc(tmp_size);
			if(tmp_buf == NULL)
			{
				msg_print("ERROR:mallocでの領域確保に失敗？");
				err = 1;
			}
			else
			{
				rewind(fp_tmp);
				n = fread(tmp_buf,1,tmp_size,fp_tmp);
				if (n != tmp_size)
				{
					msg_format("ERROR:セーブファイルの読み込みが不完全 (%d/%d)", n, tmp_size);
					err = 1;
				}
				else
					buf_append(score,tmp_buf,tmp_size);
			}
			free(tmp_buf);

			my_fclose(fp_tmp);
		}
	}

	buf_sprintf(score, "--%s--\r\n", MULTIPART_BOUNDARY);//最後のバウンダリの後ろにはさらに--が要る


//v2.1.7
//#ifdef WINDOWS
#if defined(WINDOWS) && !defined(USE_WINHTTP)
	if (WSAStartup(wVersionRequested, &wsaData))
	{
		msg_print("Report: WSAStartup failed.");
		err = 1;
		goto report_end;
	}
#endif

#ifdef MACINTOSH
#if TARGET_API_MAC_CARBON
	err = InitOpenTransportInContext(kInitOTForApplicationMask, NULL);
#else
	err = InitOpenTransport();
#endif
	if (err != noErr)
	{
		msg_print("Report: OpenTransport failed.");
		return 1;
	}
#endif

	Term_clear();

//v2.1.7
#ifdef USE_WINHTTP

	if (!err) while (1)
	{
		bool conn_fail = FALSE;

		prt("接続中...", 0, 0);
		Term_fresh();

		if (winhttp_post_score(score, &conn_fail))
		{
			/* 送信成功 */
			break;
		}

		if (!conn_fail)
		{
			/* 接続はできたがサーバがエラーを返した。再試行しない */
			err = 1;
			break;
		}

		/* 接続自体に失敗した場合のみ再試行を尋ねる */
		prt("スコア・サーバへの接続に失敗しました。", 0, 0);
		(void)inkey();

		if (!get_check_strict("もう一度接続を試みますか? ", CHECK_NO_HISTORY))
		{
			err = 1;
			break;
		}
	}

#else /* USE_WINHTTP */


	if(!err) while (1)
	{
		char buff[160];
#ifdef JP
		prt("接続中...", 0, 0);
#else
		prt("connecting...", 0, 0);
#endif
		Term_fresh();

		/* プロキシを設定する */
		set_proxy(HTTP_PROXY, HTTP_PROXY_PORT);

		/* Connect to the score server */
		sd = connect_server(HTTP_TIMEOUT, SCORE_SERVER, SCORE_PORT);


		if (!(sd < 0)) break;
#ifdef JP
		sprintf(buff, "スコア・サーバへの接続に失敗しました。(%s)", soc_err());
#else
		sprintf(buff, "Failed to connect to the score server.(%s)", soc_err());
#endif
		prt(buff, 0, 0);
		(void)inkey();

#ifdef JP
		if (!get_check_strict("もう一度接続を試みますか? ", CHECK_NO_HISTORY))
#else
		if (!get_check_strict("Try again? ", CHECK_NO_HISTORY))
#endif
		{
			err = 1;
			goto report_end;
		}
	}



	if(!err)
	{
	#ifdef JP
		prt("スコア送信中...", 0, 0);
	#else
		prt("Sending the score...", 0, 0);
	#endif
		Term_fresh();
		http_post(sd, SCORE_PATH, score);

		//サーバからのメッセージを受信する。成功のメッセージがなかったらエラーフラグ
		if(!http_get_msg(sd))
		{
			err = 1;
		}

		disconnect_server(sd);

	}
#endif /* USE_WINHTTP */

report_end:

//v2.1.7
//#ifdef WINDOWS
#if defined(WINDOWS) && !defined(USE_WINHTTP)
	WSACleanup();
#endif

	if (score) buf_delete(score);

#ifdef MACINTOSH
#if TARGET_API_MAC_CARBON
	CloseOpenTransportInContext(NULL);
#else
	CloseOpenTransport();
#endif
#endif

	return err;
}

#endif /* WORLD_SCORE */
