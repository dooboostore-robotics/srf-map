/** "이름#id" 의 이름: 다시 켠 App (id 가 다르다) 도 같은 것으로 본다 */
export const appName = (origin = '') => origin.split('#')[0];
