#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <functional>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cassert>
#include <limits>
#include <type_traits>
using int32=int32_t; using int64=int64_t; using uint8=uint8_t; using uint32=uint32_t; using TCHAR=char;
#define TEXT(x) x
#define INDEX_NONE (-1)
#define KINDA_SMALL_NUMBER 1.e-4
#define check(x) do{ if(!(x)){fprintf(stderr,"check %s %s:%d\n",#x,__FILE__,__LINE__);abort();} }while(0)
#define checkf(x,...) do{ if(!(x)){fprintf(stderr,"checkf %s:%d ",__FILE__,__LINE__);fprintf(stderr,__VA_ARGS__);abort();} }while(0)
#define verify(x) check(x)
#define UE_LOG(c,v,...) do{ printf(__VA_ARGS__); printf("\n"); }while(0)
#define WITH_DEV_AUTOMATION_TESTS 1
template<class T> struct TNumericLimits{ static constexpr T Max(){return std::numeric_limits<T>::max();} };
template<class T> std::remove_reference_t<T>&& MoveTemp(T&& t){return static_cast<std::remove_reference_t<T>&&>(t);}
template<class T,class P> bool ShLess(const T&a,const T&b,P&p){ if constexpr(std::is_pointer_v<T>) return p(*a,*b); else return p(a,b);}
template<class T> struct TConstArrayView;
template<class T> struct TArray {
  struct Box{ bool v; }; using E=std::conditional_t<std::is_same_v<T,bool>,Box,T>;
  std::vector<E> V;
  static T& R(E&e){return reinterpret_cast<T&>(e);} static const T& R(const E&e){return reinterpret_cast<const T&>(e);}
  static E M(const T&t){ if constexpr(std::is_same_v<T,bool>) return Box{t}; else return t;}
  TArray()=default; TArray(std::initializer_list<T> l){for(auto&x:l)V.push_back(M(x));} TArray(const T*p,int32 n){for(int i=0;i<n;i++)V.push_back(M(p[i]));}
  int32 Num()const{return (int32)V.size();} bool IsEmpty()const{return V.empty();} bool IsValidIndex(int32 i)const{return i>=0&&i<Num();}
  T& operator[](int32 i){check(IsValidIndex(i));return R(V[i]);} const T& operator[](int32 i)const{check(IsValidIndex(i));return R(V[i]);}
  T& Last(){return R(V.back());} const T& Last()const{return R(V.back());}
  int32 Add(const T&t){V.push_back(M(t));return Num()-1;} int32 Add(T&&t){V.push_back(M(t));return Num()-1;}
  int32 AddUnique(const T&t){int32 i=IndexOfByKey(t);return i>=0?i:Add(t);}
  T& AddDefaulted_GetRef(){V.emplace_back();return Last();}
  void Append(const TArray&o){V.insert(V.end(),o.V.begin(),o.V.end());} void Append(const T*p,int32 n){for(int i=0;i<n;i++)V.push_back(M(p[i]));}
  void Insert(const T&t,int32 i){V.insert(V.begin()+i,M(t));}
  void Init(const T&t,int32 n){V.assign(n,M(t));} void SetNum(int32 n){V.resize(n);} void Reset(){V.clear();} void Empty(){V.clear();}
  int32 Remove(const T&t){int32 n=Num();V.erase(std::remove_if(V.begin(),V.end(),[&](const E&e){return R(e)==t;}),V.end());return n-Num();}
  template<class P> int32 RemoveAll(P p){int32 n=Num();V.erase(std::remove_if(V.begin(),V.end(),[&](const E&e){return p(R(e));}),V.end());return n-Num();}
  template<class K> int32 IndexOfByKey(const K&k)const{for(int i=0;i<Num();i++)if((*this)[i]==k)return i;return -1;}
  template<class K> bool Contains(const K&k)const{return IndexOfByKey(k)>=0;}
  template<class P> bool ContainsByPredicate(P p)const{for(auto&e:V)if(p(R(e)))return true;return false;}
  template<class P> const T* FindByPredicate(P p)const{for(auto&e:V)if(p(R(e)))return &R(e);return nullptr;}
  template<class P> void StableSort(P p){std::stable_sort(V.begin(),V.end(),[&](const E&a,const E&b){return ShLess(R(a),R(b),p);});}
  // UE Sort는 안정 정렬이 아니다. 같은 값의 순서에 기대면 드러나도록 먼저 뒤집는다.
  template<class P> void Sort(P p){std::reverse(V.begin(),V.end());StableSort(p);} void Sort(){Sort([](const T&a,const T&b){return a<b;});}
  T* GetData(){return (T*)V.data();} const T* GetData()const{return (const T*)V.data();}
  T* begin(){return GetData();} T* end(){return GetData()+Num();} const T* begin()const{return GetData();} const T* end()const{return GetData()+Num();}
};
template<class T> struct TConstArrayView{ const T*P=nullptr;int32 N=0; TConstArrayView()=default; TConstArrayView(const TArray<T>&a):P(a.GetData()),N(a.Num()){} TConstArrayView(const T*p,int32 n):P(p),N(n){}
  int32 Num()const{return N;} const T* GetData()const{return P;} const T& operator[](int32 i)const{check(i>=0&&i<N);return P[i];} TConstArrayView Left(int32 n)const{return {P,std::min(n,N)};} TConstArrayView RightChop(int32 n)const{n=std::min(n,N);return {P+n,N-n};} const T*begin()const{return P;} const T*end()const{return P+N;} };
struct FString{ std::string S; FString()=default; FString(const char*s):S(s?s:""){} FString(std::string s):S(std::move(s)){}
  const char* operator*()const{return S.c_str();} bool IsEmpty()const{return S.empty();} int32 Len()const{return (int32)S.size();} void Reset(){S.clear();}
  static std::string Lo(std::string s){for(auto&c:s)c=(char)tolower((unsigned char)c);return s;}
  bool operator==(const FString&o)const{return Lo(S)==Lo(o.S);} bool operator!=(const FString&o)const{return !(*this==o);} bool operator<(const FString&o)const{return Lo(S)<Lo(o.S);}
  FString operator+(const FString&o)const{return S+o.S;} friend FString operator+(const char*a,const FString&b){return std::string(a)+b.S;} FString& operator+=(const FString&o){S+=o.S;return *this;}
  bool Contains(const FString&o)const{return Lo(S).find(Lo(o.S))!=std::string::npos;} FString ToUpper()const{auto r=S;for(auto&c:r)c=(char)toupper((unsigned char)c);return r;}
  FString TrimStartAndEnd()const{auto a=S.find_first_not_of(" \t\r\n"),b=S.find_last_not_of(" \t\r\n");return a==std::string::npos?FString():FString(S.substr(a,b-a+1));} void TrimStartAndEndInline(){*this=TrimStartAndEnd();}
  int32 ParseIntoArray(TArray<FString>&o,const char*d,bool cull=true)const{o.Reset();size_t p=0,l=strlen_(d);for(;;){auto q=S.find(d,p);std::string t=S.substr(p,q==std::string::npos?q:q-p);if(!cull||!t.empty())o.Add(FString(t));if(q==std::string::npos)break;p=q+l;}return o.Num();}
  static size_t strlen_(const char*d){return std::string(d).size();}
  int32 ParseIntoArrayLines(TArray<FString>&o)const{std::string t;for(char c:S)if(c!='\r')t+=c;return FString(t).ParseIntoArray(o,"\n");}
  static FString Printf(const char*f,...){va_list a;va_start(a,f);va_list b;va_copy(b,a);int n=vsnprintf(nullptr,0,f,a);std::string r(n,0);vsnprintf(r.data(),n+1,f,b);va_end(a);va_end(b);return r;}
  static FString Join(const TArray<FString>&a,const char*d){std::string r;for(int i=0;i<a.Num();i++){if(i)r+=d;r+=a[i].S;}return r;} };
template<class K,class V> struct TPair{K Key;V Value;TPair()=default;TPair(const K&k,const V&v):Key(k),Value(v){}};
template<class K,class V> struct TMap{ std::vector<TPair<K,V>> P; std::map<K,int> I;
  TMap()=default; TMap(std::initializer_list<TPair<K,V>> l){for(auto&x:l)Add(x.Key,x.Value);}
  V& Add(const K&k,const V&v){auto it=I.find(k);if(it!=I.end())return P[it->second].Value=v;I[k]=(int)P.size();P.push_back({k,v});return P.back().Value;} V& Add(const K&k){return Add(k,V());}
  V* Find(const K&k){auto it=I.find(k);return it==I.end()?nullptr:&P[it->second].Value;} const V* Find(const K&k)const{return const_cast<TMap*>(this)->Find(k);}
  V& FindOrAdd(const K&k){if(auto*v=Find(k))return *v;return Add(k,V());} V FindRef(const K&k)const{auto*v=Find(k);return v?*v:V();} V& FindChecked(const K&k){auto*v=Find(k);check(v);return *v;} const V& FindChecked(const K&k)const{auto*v=Find(k);check(v);return *v;}
  const V& operator[](const K&k)const{return FindChecked(k);} V& operator[](const K&k){return FindChecked(k);} bool Contains(const K&k)const{return I.count(k);} int32 Num()const{return P.size();} bool IsEmpty()const{return P.empty();} void Reset(){P.clear();I.clear();}
  int32 Remove(const K&k){auto it=I.find(k);if(it==I.end())return 0;P.erase(P.begin()+it->second);I.clear();for(size_t i=0;i<P.size();i++)I[P[i].Key]=(int)i;return 1;}
  void GetKeys(TArray<K>&o)const{o.Reset();for(auto&x:P)o.Add(x.Key);} auto begin(){return P.begin();} auto end(){return P.end();} auto begin()const{return P.begin();} auto end()const{return P.end();} };
template<class T> struct TSet{std::set<T> S;void Add(const T&t){S.insert(t);}bool Contains(const T&t)const{return S.count(t);}int32 Num()const{return S.size();}};
template<class T> struct TSharedRef;
template<class T> struct TSharedPtr{std::shared_ptr<T> P;TSharedPtr()=default;TSharedPtr(std::nullptr_t){}TSharedPtr(std::shared_ptr<T> p):P(std::move(p)){} template<class U,class=std::enable_if_t<std::is_convertible_v<U*,T*>>> TSharedPtr(const TSharedPtr<U>&o):P(o.P){} template<class U,class=std::enable_if_t<std::is_convertible_v<U*,T*>>> TSharedPtr(const TSharedRef<U>&o):P(o.P){}
  bool IsValid()const{return (bool)P;} explicit operator bool()const{return (bool)P;} T* operator->()const{return P.get();} T& operator*()const{return *P;} T* Get()const{return P.get();} TSharedRef<T> ToSharedRef()const; };
template<class T> struct TSharedRef{std::shared_ptr<T> P;TSharedRef(std::shared_ptr<T> p):P(std::move(p)){} T* operator->()const{return P.get();} T& operator*()const{return *P;}};
template<class T> TSharedRef<T> TSharedPtr<T>::ToSharedRef()const{return TSharedRef<T>(P);}
template<class T,class...A> TSharedRef<T> MakeShared(A&&...a){return TSharedRef<T>(std::make_shared<T>(std::forward<A>(a)...));}
template<class T> struct TUniquePtr:std::unique_ptr<T>{using std::unique_ptr<T>::unique_ptr;};
template<class T> struct TOptional{std::optional<T> O;TOptional()=default;TOptional(const T&t):O(t){}bool IsSet()const{return O.has_value();}T&GetValue(){return *O;}const T&GetValue()const{return *O;}T*operator->(){return &*O;}const T*operator->()const{return &*O;}void Reset(){O.reset();}TOptional&operator=(const T&t){O=t;return *this;}};
struct FMath{ template<class T>static T Max(T a,T b){return a<b?b:a;} template<class T>static T Min(T a,T b){return b<a?b:a;} template<class T>static T Abs(T a){return a<0?-a:a;} static double Sqrt(double x){return std::sqrt(x);} static double Square(double x){return x*x;} static double CeilToDouble(double x){return std::ceil(x);} static int64 RoundToInt64(double x){return (int64)std::floor(x+0.5);} static bool IsNearlyEqual(double a,double b,double e=1e-8){return std::abs(a-b)<=e;} };
struct FCString{static double Atod(const char*s){return atof(s);}};
struct FTimespan{double S;double GetTotalSeconds()const{return S;}};
struct FDateTime{double S=0;FTimespan operator-(const FDateTime&o)const{return {S-o.S};} static bool ParseIso8601(const char*s,FDateTime&o){int y,m,d,h,mi,se=0,n=0;if(sscanf(s,"%d-%d-%dT%d:%d%n",&y,&m,&d,&h,&mi,&n)!=5)return false;s+=n;double fr=0;if(*s==':'){se=atoi(s+1);s+=3;if(*s=='.'){char*e;fr=strtod(s,&e);s=e;}}int off=0;if(*s=='+'||*s=='-'){int a=0,b=0;sscanf(s+1,"%d:%d",&a,&b);off=(*s=='+'?1:-1)*(a*3600+b*60);}
  int yy=y-(m<=2);int era=yy/400;unsigned yo=yy-era*400;unsigned doy=(153*(m+(m>2?-3:9))+2)/5+d-1;unsigned doe=yo*365+yo/4-yo/100+doy;double days=era*146097.0+doe-719468;o.S=days*86400+h*3600+mi*60+se+fr-off;return true;}};

template<class F> using TFunction=std::function<F>; template<class F> using TFunctionRef=std::function<F>;
